#include "uci.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <exception>
#include <istream>
#include <new>
#include <optional>
#include <sstream>

#include "debug.hpp"
#include "evaluate.hpp"
#include "move_gen.hpp"

using std::string;

namespace Chess
{

static constexpr int default_hash     = 64;
static constexpr int max_hash         = 16384;
static constexpr int max_threads      = 128;
static constexpr int max_multipv      = 218;
static constexpr int default_overhead = 30;
static constexpr int max_overhead     = 5000;
static constexpr int max_perft_depth  = 32;
static constexpr int default_bench_depth = 11;

// Far longer than the moves of any game, "position" being the longest command
static constexpr size_t max_line_size = 1 << 20;

static const string commands[] = {
   "uci", "debug", "isready", "setoption", "register", "ucinewgame", "position", "go",
   "stop", "ponderhit", "quit", "d", "eval", "bench", "help",
};

static bool is_command(const string& token) {
   return std::find(std::begin(commands), std::end(commands), token) != std::end(commands);
}

static bool is_go_parameter(const string& token) {
   static const string parameters[] = {
      "searchmoves", "ponder", "infinite", "depth", "nodes", "movetime", "wtime", "btime", "winc", "binc", "movestogo",
      "mate", "perft",
   };
   return std::find(std::begin(parameters), std::end(parameters), token) != std::end(parameters);
}

static string to_lower(string str) {
   for (char& c: str) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
   return str;
}

static std::optional<int64_t> parse_number(const string& str) {
   int64_t res = 0;
   const char* begin = str.data();
   const char* end = begin + str.size();
   if (begin != end && *begin == '+') ++begin;
   const auto [last, error] = std::from_chars(begin, end, res);
   if (error != std::errc{} || last != end || begin == end) return std::nullopt;
   return res;
}

static string score_to_string(int score) {
   if (is_mate_score(score)) return "mate " + std::to_string(mate_distance(score));
   return "cp " + std::to_string(score);
}

static string info_to_string(const SearchInfo& info) {
   std::ostringstream res;
   res << "info depth " << info.depth;
   // There is only a score when the game is already over
   if (info.depth == 0) {
      res << " score " << score_to_string(info.score);
      return res.str();
   }
   res << " seldepth " << info.selective_depth
       << " multipv " << info.multipv
       << " score " << score_to_string(info.score);
   if (info.bound == LowerBound) res << " lowerbound";
   if (info.bound == UpperBound) res << " upperbound";
   res << " nodes " << info.nodes
       << " nps " << info.nodes_per_second
       << " hashfull " << info.hashfull
       << " time " << info.time_ms
       << " pv";
   for (const Move m: info.pv) res << ' ' << move_to_string(m);
   return res.str();
}

Uci::Uci(Output output) : output_{ std::move(output) }, engine_{ default_hash } {
   engine_.set_move_overhead(std::chrono::milliseconds{ default_overhead });
}

Uci::~Uci() {
   stop();
}

void Uci::print(const string& line) {
   std::lock_guard<std::mutex> lock{ output_mutex_ };
   output_(line);
}

void Uci::print_error(const string& message) {
   had_errors_ = true;
   print("info string error: " + message);
}

bool Uci::execute(const string& line) {
   Tokens tokens;
   std::istringstream stream{ line };
   for (string token; stream >> token; ) tokens.push_back(token);
   if (tokens.empty()) return true;

   // The protocol asks to ignore unknown words, even in front of a command
   const auto first = std::find_if(tokens.begin(), tokens.end(), is_command);
   if (first == tokens.end()) {
      print_error("unknown command " + quote(tokens[0]) + ", try 'help'");
      return true;
   }
   tokens.erase(tokens.begin(), first);
   const string& command = tokens[0];

   if      (command == "quit")       { stop(); return false; }
   else if (command == "uci")        identify();
   else if (command == "isready")    print("readyok");
   else if (command == "setoption")  set_option(tokens);
   else if (command == "ucinewgame") new_game();
   else if (command == "position")   set_position(tokens);
   else if (command == "go")         go(tokens);
   else if (command == "stop")       stop();
   else if (command == "ponderhit")  { pondering_ = false; engine_.ponderhit(); }
   else if (command == "d")          show();
   else if (command == "eval")       print("info string static evaluation " + std::to_string(evaluate(pos_))
                                           + " cp for " + (pos_.side_to_move() == White ? "white" : "black"));
   else if (command == "bench")      bench(tokens);
   else if (command == "help") {
      print("UCI commands: uci isready ucinewgame setoption position go stop ponderhit quit");
      print("go: depth nodes movetime wtime btime winc binc movestogo mate searchmoves ponder infinite perft");
      print("other commands: d (show the board), eval (static evaluation), bench [depth]");
   }
   // "debug" and "register" are valid, but there is nothing to do
   return true;
}

void Uci::loop(std::istream& in) {
   string line;
   bool too_long = false;
   for (int c; (c = in.get()) != std::istream::traits_type::eof(); ) {
      if (c != '\n') {
         if (line.size() < max_line_size) line += char(c);
         else too_long = true;
         continue;
      }
      if (too_long) print_error("line too long, ignored");
      else if (!execute(line)) return;
      line.clear();
      too_long = false;
   }
   // The last line may not be terminated
   if (!too_long && !execute(line)) return;
   finish();
}

void Uci::finish() {
   if (endless_ || pondering_) stop();
   engine_.wait();
   if (perft_thread_.joinable()) perft_thread_.join();
}

void Uci::stop() {
   perft_stop_ = true;
   engine_.stop();
   engine_.wait();
   if (perft_thread_.joinable()) perft_thread_.join();
}

void Uci::new_game() {
   stop();
   engine_.clear();
}

void Uci::identify() {
   auto spin = [&](const char* name, int value, int min, int max) {
      print("option name " + string(name) + " type spin default " + std::to_string(value)
            + " min " + std::to_string(min) + " max " + std::to_string(max));
   };
   print("id name Chess-Engine 2.0");
   print("id author ibra-kdbra");
   spin("Hash", default_hash, 1, max_hash);
   print("option name Clear Hash type button");
   spin("Threads", 1, 1, max_threads);
   spin("MultiPV", 1, 1, max_multipv);
   spin("Move Overhead", default_overhead, 0, max_overhead);
   print("option name Ponder type check default false");
   print("uciok");
}

// setoption name <name, may contain spaces> [value <value>]
void Uci::set_option(const Tokens& tokens) {
   if (is_busy()) return print_error("options can't be changed during a search");
   const auto value_token = std::find(tokens.begin(), tokens.end(), "value");
   string name;
   for (auto it = tokens.begin() + 1; it != value_token; ++it) {
      if (it == tokens.begin() + 1 && *it == "name") continue;
      name += (name.empty() ? "" : " ") + *it;
   }
   const string value = value_token != tokens.end() && value_token + 1 != tokens.end() ? value_token[1] : "";
   const string key = to_lower(name);

   auto number = [&](int min, int max) -> std::optional<int> {
      const auto n = parse_number(value);
      if (!n) {
         print_error("option " + quote(name) + " needs a number, got " + quote(value));
         return std::nullopt;
      }
      const auto clamped = std::clamp<int64_t>(*n, min, max);
      if (clamped != *n) print("info string option " + name + " set to " + std::to_string(clamped));
      return int(clamped);
   };

   if (key == "hash") {
      if (const auto n = number(1, max_hash)) {
         const size_t size = engine_.set_hash_size(*n);
         if (size < size_t(*n)) print("info string not enough memory, the hash table uses " + std::to_string(size) + " MB");
      }
   }
   else if (key == "clear hash") engine_.clear();
   else if (key == "threads") {
      if (const auto n = number(1, max_threads)) {
         const int count = engine_.set_threads(*n);
         if (count < *n) print("info string not enough memory, only " + std::to_string(count) + " threads can be used");
      }
   }
   else if (key == "multipv") {
      if (const auto n = number(1, max_multipv)) engine_.set_multipv(*n);
   }
   else if (key == "move overhead") {
      if (const auto n = number(0, max_overhead)) engine_.set_move_overhead(std::chrono::milliseconds{ *n });
   }
   else if (key == "ponder") {
      // Only tells the interface that "go ponder" is supported
   }
   else print_error("unknown option " + quote(name));
}

// position startpos|fen <fen> [moves <move> ...]
void Uci::set_position(const Tokens& tokens) {
   const auto moves = std::find(tokens.begin(), tokens.end(), "moves");
   const string type = tokens.size() > 1 ? tokens[1] : "";
   valid_position_ = false;
   try {
      Position pos;
      if (type == "fen") {
         string fen;
         for (auto it = tokens.begin() + 2; it < moves; ++it) fen += *it + ' ';
         pos = Position{ fen };
      }
      else if (type != "startpos") {
         return print_error("expected 'startpos' or 'fen' after 'position'");
      }
      else if (moves - tokens.begin() > 2) {
         return print_error("expected 'moves' instead of " + quote(tokens[2]));
      }
      for (auto it = moves; it != tokens.end(); ++it) {
         if (it == moves) continue;
         const Move m = move_from_string(pos, to_lower(*it));
         if (!m) return print_error("illegal move " + quote(*it) + " in " + pos.fen());
         pos.make(m);
      }
      pos_ = pos;
      valid_position_ = true;
   }
   catch (const FenError& e) {
      print_error(string("invalid fen: ") + e.what());
   }
}

void Uci::go(const Tokens& tokens) {
   using ms = std::chrono::milliseconds;
   // The interface is waiting for a move: tell it that there won't be any
   auto refuse = [this](const string& reason) {
      print_error(reason);
      print("bestmove 0000");
   };
   stop();
   if (!valid_position_) return refuse("there is no valid position");

   SearchLimits limits;
   bool limited = false;
   std::optional<int> perft_depth;
   for (size_t i = 1; i < tokens.size(); ++i) {
      const string& name = tokens[i];
      if (name == "infinite") { limits.infinite = true; continue; }
      if (name == "ponder") { limits.ponder = true; continue; }
      if (name == "searchmoves") {
         // Up to the next parameter: an illegal move doesn't hide the ones after it
         string illegal;
         for (; i + 1 < tokens.size() && !is_go_parameter(tokens[i + 1]); ++i) {
            const Move m = move_from_string(pos_, to_lower(tokens[i + 1]));
            if (m) limits.search_moves.push_back(m);
            else if (illegal.empty()) illegal = quote(tokens[i + 1]);
         }
         if (limits.search_moves.empty()) return refuse("no legal move after 'searchmoves'");
         if (!illegal.empty()) print_error("illegal move " + illegal + " ignored");
         continue;
      }

      if (!is_go_parameter(name)) {
         print_error("unknown parameter " + quote(name) + " ignored");
         continue;
      }
      const auto value = i + 1 < tokens.size() ? parse_number(tokens[i + 1]) : std::nullopt;
      if (!value) return refuse("'" + name + "' needs a number");
      ++i;

      // Clocks can be negative when the interface allows for some lag
      constexpr int64_t max_ms = int64_t(1) << 40;
      const ms time{ std::clamp<int64_t>(*value, 1, max_ms) };
      if      (name == "depth")     limits.depth = int(std::clamp<int64_t>(*value, 1, max_depth));
      else if (name == "nodes")     limits.nodes = uint64_t(std::max<int64_t>(*value, 1));
      else if (name == "movetime")  limits.movetime = time;
      else if (name == "wtime")     limits.time[White] = time;
      else if (name == "btime")     limits.time[Black] = time;
      else if (name == "winc")      limits.increment[White] = ms{ std::clamp<int64_t>(*value, 0, max_ms) };
      else if (name == "binc")      limits.increment[Black] = ms{ std::clamp<int64_t>(*value, 0, max_ms) };
      else if (name == "movestogo") limits.moves_to_go = int(std::clamp<int64_t>(*value, 0, 1000));
      else if (name == "mate")      limits.mate = int(std::clamp<int64_t>(*value, 1, max_depth / 2));
      else if (name == "perft")     perft_depth = int(std::clamp<int64_t>(*value, 0, max_perft_depth));
      if (name != "winc" && name != "binc" && name != "movestogo") limited = true;
   }

   if (perft_depth) return start_perft(*perft_depth);

   endless_ = !limited || limits.infinite;
   pondering_ = limits.ponder;
   try {
      engine_.start(pos_, limits,
         [this](const SearchInfo& info) { print(info_to_string(info)); },
         [this](const SearchResult& result) {
            string line = "bestmove " + move_to_string(result.best);
            if (result.ponder) line += " ponder " + move_to_string(result.ponder);
            print(line);
         }
      );
   }
   catch (const std::exception& e) {
      refuse(string("the search can't be started: ") + e.what());
   }
}

void Uci::start_perft(int depth) {
   endless_ = pondering_ = false;
   perft_stop_ = false;
   perft_running_ = true;
   auto count = [this, depth, pos = pos_]() mutable {
      uint64_t total = depth == 0;
      MoveList moves;
      if (depth > 0) generate_legal_moves(pos, moves);
      for (const Move m: moves) {
         pos.make(m);
         const uint64_t nodes = perft(pos, depth - 1, &perft_stop_);
         pos.unmake();
         if (perft_stop_) break;
         total += nodes;
         print(move_to_string(m) + ": " + std::to_string(nodes));
      }
      print("");
      print(perft_stop_ ? "info string perft stopped" : "Nodes searched: " + std::to_string(total));
      perft_running_ = false;
   };
   try {
      perft_thread_ = std::thread(std::move(count));
   }
   catch (const std::exception& e) {
      perft_running_ = false;
      print_error(string("perft can't be started: ") + e.what());
   }
}

void Uci::show() {
   std::ostringstream stream;
   print_board(stream, pos_);
   std::istringstream lines{ stream.str() };
   for (string line; std::getline(lines, line); ) print(line);
   if (!valid_position_) print("info string this is the last valid position");
}

void Uci::bench(const Tokens& tokens) {
   stop();
   int depth = default_bench_depth;
   if (tokens.size() > 1) {
      const auto n = parse_number(tokens[1]);
      if (!n || *n < 1 || *n > 30) return print_error("bench needs a depth between 1 and 30");
      depth = int(*n);
   }
   BenchResult res;
   try {
      res = run_bench(depth, [this](const string& line) { print(line); });
   }
   catch (const std::bad_alloc&) {
      return print_error("not enough memory for bench");
   }
   print("Depth: " + std::to_string(depth));
   print("Nodes: " + std::to_string(res.nodes));
   print("Time:  " + std::to_string(res.time_ms) + " ms");
   print("Speed: " + std::to_string(res.nodes * 1000 / std::max<int64_t>(1, res.time_ms)) + " nodes/second");
}

BenchResult run_bench(int depth, const std::function<void(const string&)>& output) {
   static const string positions[] = {
      standard_chess,
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
      "r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N2N2/PP2BPPP/R1BQ1RK1 w - - 0 9",
      "r2q1rk1/1b1nbppp/p2ppn2/1p6/3NPP2/1BN1B3/PPP1Q1PP/R4RK1 b - - 0 12",
      "2r3k1/pp3ppp/4pn2/3p4/3P4/2N1P3/PP3PPP/2R3K1 w - - 0 20",
      "8/8/1p1k4/p1p2p2/P1P2P2/1P1K4/8/8 w - - 0 40",
      "8/5pk1/6p1/3R3p/r6P/6P1/5PK1/8 w - - 0 45",
      "8/8/8/3k4/8/2BN4/3K4/8 w - - 0 1",
      "3r1rk1/p4ppp/1p2pq2/8/2P5/2Q3P1/PP3P1P/3RR1K1 w - - 0 24",
   };
   BenchResult res;
   Engine engine{ 16 };
   SearchLimits limits;
   limits.depth = depth;
   const auto start = std::chrono::steady_clock::now();
   for (const string& fen: positions) {
      engine.clear();
      const SearchResult result = engine.search(Position{ fen }, limits);
      res.nodes += result.nodes;
      if (output) output(fen + ": " + move_to_string(result.best) + ", " + std::to_string(result.nodes) + " nodes");
   }
   res.time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
   return res;
}

} // namespace Chess
