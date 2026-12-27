#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <sstream>
#include <thread>

#include <gtest/gtest.h>

#include "test_utils.hpp"
#include "uci.hpp"

using namespace test;

namespace
{

// Plays the part of the interface
class Session {
public:
   Session() : uci{ [this](const std::string& line) { receive(line); } } {}

   bool send(const std::string& line) { return uci.execute(line); }

   // The next line starting with a prefix, or an empty string after 20 seconds
   std::string wait_for(const std::string& prefix) {
      std::unique_lock<std::mutex> lock{ mutex };
      std::string found;
      const bool ok = condition.wait_for(lock, std::chrono::seconds{ 20 }, [&] {
         while (!lines.empty()) {
            const std::string line = lines.front();
            lines.pop_front();
            if (line.compare(0, prefix.size(), prefix) == 0) {
               found = line;
               return true;
            }
         }
         return false;
      });
      EXPECT_TRUE(ok) << "no line starts with " << prefix;
      return found;
   }

   // Everything received since the last call
   std::vector<std::string> take() {
      std::lock_guard<std::mutex> lock{ mutex };
      std::vector<std::string> res{ lines.begin(), lines.end() };
      lines.clear();
      return res;
   }

   std::string best_move() {
      std::istringstream line{ wait_for("bestmove") };
      std::string word, move;
      line >> word >> move;
      return move;
   }

private:
   void receive(const std::string& line) {
      EXPECT_EQ(line.find('\n'), std::string::npos);
      std::lock_guard<std::mutex> lock{ mutex };
      lines.push_back(line);
      condition.notify_all();
   }

   std::mutex mutex;
   std::condition_variable condition;
   std::deque<std::string> lines;
   // Last, because its destructor may still send a line
   Uci uci;
};

bool is_legal(const Position& pos, const std::string& move) {
   return bool(move_from_string(pos, move));
}

} // namespace

TEST(Uci, Handshake) {
   Session session;
   EXPECT_TRUE(session.send("uci"));
   const auto lines = session.take();
   ASSERT_GT(lines.size(), 3u);
   EXPECT_EQ(lines[0].substr(0, 8), "id name ");
   EXPECT_EQ(lines[1].substr(0, 10), "id author ");
   EXPECT_EQ(lines.back(), "uciok");
   for (size_t i = 2; i + 1 < lines.size(); ++i) EXPECT_EQ(lines[i].substr(0, 12), "option name ") << lines[i];

   session.send("isready");
   EXPECT_EQ(session.take(), std::vector<std::string>{ "readyok" });
   EXPECT_FALSE(session.send("quit"));
}

TEST(Uci, PlaysAGame) {
   Session session;
   session.send("ucinewgame");
   Position pos;
   std::string moves;
   for (int ply = 0; ply < 30 && !legal_moves(pos).empty(); ++ply) {
      session.send("position startpos" + (moves.empty() ? "" : " moves" + moves));
      session.send(ply % 2 ? "go depth 4" : "go wtime 500 btime 500 winc 10 binc 10");
      const std::string best = session.best_move();
      ASSERT_TRUE(is_legal(pos, best)) << pos.fen() << " " << best;
      pos.make(move_from_string(pos, best));
      moves += " " + best;
   }
}

TEST(Uci, InfoLines) {
   Session session;
   session.send("position startpos");
   session.send("go depth 6");
   session.wait_for("info depth 6 ");
   session.best_move();
   session.send("position fen r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4");
   session.send("go depth 3");
   std::string line = session.wait_for("info depth 3 ");
   for (const char* part: { " seldepth ", " multipv 1 ", " score mate 1 ", " nodes ", " nps ", " hashfull ", " time ", " pv h5f7" }) {
      EXPECT_NE(line.find(part), std::string::npos) << part << " in " << line;
   }
   EXPECT_EQ(session.wait_for("bestmove"), "bestmove h5f7");

   // The game is already over
   session.send("position fen 7k/8/5KQ1/8/8/8/8/8 b - - 0 1");
   session.send("go depth 3");
   EXPECT_EQ(session.wait_for("info"), "info depth 0 score cp 0");
   EXPECT_EQ(session.wait_for("bestmove"), "bestmove 0000");
   session.send("position startpos moves f2f3 e7e5 g2g4 d8h4");
   session.send("go movetime 100");
   EXPECT_EQ(session.wait_for("info"), "info depth 0 score mate 0");
   EXPECT_EQ(session.wait_for("bestmove"), "bestmove 0000");
}

TEST(Uci, StopAndReadyDuringSearch) {
   Session session;
   session.send("position fen " + kiwipete);
   for (const char* command: { "go", "go infinite", "go ponder wtime 1000 btime 1000", "go depth 100" }) {
      session.send(command);
      session.wait_for("info depth 3 ");
      session.send("isready");
      session.wait_for("readyok");
      session.send("stop");
      // The answer was sent before `stop` returned
      std::string answer;
      for (const auto& line: session.take()) if (line.compare(0, 8, "bestmove") == 0) answer = line;
      EXPECT_FALSE(answer.empty()) << command;
   }
   // Nothing to stop: nothing to say
   session.send("stop");
   EXPECT_TRUE(session.take().empty());
}

TEST(Uci, PonderhitStartsTheClock) {
   Session session;
   session.send("position startpos moves e2e4 e7e5");
   session.send("go ponder wtime 300 btime 300");
   session.wait_for("info depth 4 ");
   session.send("ponderhit");
   EXPECT_FALSE(session.best_move().empty());
}

TEST(Uci, InfiniteAnalysisOfAFinishedGame) {
   Session session;
   session.send("position fen 7k/8/5KQ1/8/8/8/8/8 b - - 0 1");
   session.send("go infinite");
   EXPECT_EQ(session.wait_for("info"), "info depth 0 score cp 0");
   std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
   // "Do not exit the search without being told so in this mode!"
   EXPECT_TRUE(session.take().empty());
   session.send("stop");
   EXPECT_EQ(session.take(), std::vector<std::string>{ "bestmove 0000" });
}

TEST(Uci, IllegalSearchMovesDoNotHideTheOthers) {
   Session session;
   session.send("go searchmoves e2e5 a2a3 junk depth 3");
   EXPECT_EQ(session.wait_for("info string"), "info string error: illegal move 'e2e5' ignored");
   EXPECT_EQ(session.best_move(), "a2a3");
}

TEST(Uci, NewCommandsReplaceTheSearch) {
   Session session;
   session.send("position startpos");
   session.send("go infinite");
   session.send("position startpos moves e2e4");
   session.send("go depth 2");
   // One answer for each "go", in the right order
   EXPECT_TRUE(is_legal(Position{}, session.best_move()));
   Position next;
   next.make(move_from_string(next, "e2e4"));
   EXPECT_TRUE(is_legal(next, session.best_move()));
   session.send("go infinite");
   session.send("ucinewgame");
   session.best_move();
}

TEST(Uci, Options) {
   Session session;
   session.send("setoption name Hash value 8");
   session.send("setoption name hash value 1");
   session.send("setoption name Clear Hash");
   session.send("setoption name Threads value 2");
   session.send("setoption name Move Overhead value 100");
   session.send("setoption name Ponder value true");
   session.send("setoption name MultiPV value 2");
   EXPECT_TRUE(session.take().empty());
   session.send("go depth 3");
   session.wait_for("info depth 3 seldepth");
   EXPECT_NE(session.wait_for("info depth 3 seldepth").find(" multipv 2 "), std::string::npos);
   session.best_move();

   session.send("setoption name Threads value 0");
   EXPECT_EQ(session.take(), std::vector<std::string>{ "info string option Threads set to 1" });
   for (const char* command: {
      "setoption", "setoption name", "setoption name Hash", "setoption name Hash value", "setoption name Hash value x",
      "setoption name Hash value 99999999999999999999", "setoption name Contempt value 3", "setoption value 3",
   }) {
      session.send(command);
      const auto lines = session.take();
      ASSERT_EQ(lines.size(), 1u) << command;
      EXPECT_EQ(lines[0].substr(0, 18), "info string error:") << command;
   }
   session.send("go infinite");
   session.send("setoption name Hash value 2");
   session.wait_for("info string error: options can't be changed");
   session.send("stop");
}

TEST(Uci, GoPerft) {
   Session session;
   session.send("position fen " + kiwipete);
   session.send("go perft 3");
   EXPECT_EQ(session.wait_for("e1g1"), "e1g1: 2059");
   EXPECT_EQ(session.wait_for("Nodes searched"), "Nodes searched: 97862");
   session.send("go perft 30");
   session.send("isready");
   session.wait_for("readyok");
   session.send("stop");
   session.wait_for("info string perft stopped");
}

TEST(Uci, InvalidPositionsGiveNoMove) {
   Session session;
   for (const char* command: {
      "position", "position junk", "position fen", "position fen 8/8/8/8/8/8/8/8 w - - 0 1",
      "position fen junk w - - 0 1 moves e2e4", "position startpos moves e2e5", "position startpos moves e2e4 e2e4",
      "position startpos moves 0000", "position startpos moves e7e8q", "position moves e2e4", "position startpos e2e4",
   }) {
      session.send(command);
      EXPECT_EQ(session.take().size(), 1u) << command;
      session.send("go depth 1");
      EXPECT_EQ(session.best_move(), "0000") << command;
   }
   session.send("position startpos moves E2E4");
   session.send("go depth 1");
   EXPECT_NE(session.best_move(), "0000");
}

TEST(Uci, UnknownWordsAreIgnored) {
   Session session;
   for (const char* command: { "", "   ", "\t", "xyzzy", "\xFF\xFE\x01", "debug on", "register later" }) {
      EXPECT_TRUE(session.send(command));
   }
   session.take();
   // As in the example of the protocol
   session.send("joho isready");
   EXPECT_EQ(session.take(), std::vector<std::string>{ "readyok" });

   for (const char* command: { "go depth", "go depth x", "go nodes 99999999999999999999", "go searchmoves e2e5", "go wtime" }) {
      session.send(command);
      const auto lines = session.take();
      // The interface must not wait forever for a move
      ASSERT_EQ(lines.size(), 2u) << command;
      EXPECT_EQ(lines[0].substr(0, 18), "info string error:") << command;
      EXPECT_EQ(lines[1], "bestmove 0000") << command;
   }
   for (const char* command: { "go depth -5", "go nodes 0", "go movetime -1", "go wtime -100 btime -100", "go wtime 0 btime 0 movestogo -3",
                               "go mate 1", "go depth 1 xyzzy", "go btime 100", "go searchmoves e2e4 d2d4 depth 3" }) {
      session.send(command);
      EXPECT_TRUE(is_legal(Position{}, session.best_move())) << command;
   }
}

// Random sequences of valid and invalid words: anything goes, but not a crash,
// nor an illegal move
TEST(Uci, RandomInput) {
   const std::vector<std::string> words {
      "uci", "isready", "ucinewgame", "position", "startpos", "fen", "moves", "e2e4", "e7e5", "g1f3", "a7a8q", "0000",
      "go", "depth", "nodes", "movetime", "wtime", "btime", "winc", "movestogo", "mate", "perft", "ponder", "searchmoves",
      "stop", "ponderhit", "d", "eval", "setoption", "name", "value", "Hash", "Clear", "MultiPV", "Move", "Overhead",
      "-1", "0", "1", "2", "3", "99999999999999999999999", "junk", "\x01\xFF", "8/8/8/8/8/8/8/8", "w", "-", "KQkq",
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR", "4k3/8/8/8/8/8/8/4K2R", "K",
   };
   std::mt19937 random{ 99 };
   Session session;
   for (int i = 0; i < 1500; ++i) {
      std::string line;
      for (unsigned n = 1 + random() % 8; n--; ) line += words[random() % words.size()] + (random() % 10 ? " " : "\t");
      ASSERT_TRUE(session.send(line)) << line;
      if (random() % 4 == 0) session.send("stop");
   }
   session.send("stop");
   session.take();
   session.send("isready");
   EXPECT_EQ(session.take(), std::vector<std::string>{ "readyok" });
   session.send("position startpos");
   session.send("go depth 3");
   EXPECT_TRUE(is_legal(Position{}, session.best_move()));
}

TEST(Uci, LoopReadsUntilTheEnd) {
   std::vector<std::string> output;
   std::string input = "position startpos\r\nisready\r\n" + std::string(3 << 20, 'x') + "\n";
   {
      // The search is finished even though the input ends before, and without newline
      std::istringstream in{ input + "go depth 5" };
      Uci uci{ [&](const std::string& line) { output.push_back(line); } };
      uci.loop(in);
   }
   ASSERT_GT(output.size(), 3u);
   EXPECT_EQ(output[0], "readyok");
   EXPECT_EQ(output[1], "info string error: line too long, ignored");
   EXPECT_EQ(output.back().substr(0, 9), "bestmove ");
   EXPECT_EQ(output[output.size() - 2].substr(0, 13), "info depth 5 ");

   // A search without limit is stopped instead of running forever
   output.clear();
   std::istringstream infinite{ "go infinite\n" };
   Uci uci{ [&](const std::string& line) { output.push_back(line); } };
   uci.loop(infinite);
   EXPECT_EQ(output.back().substr(0, 9), "bestmove ");

   output.clear();
   std::istringstream quit{ "quit\nisready\n" };
   uci.loop(quit);
   EXPECT_TRUE(output.empty());
}

TEST(Uci, BenchIsReproducible) {
   const BenchResult first = run_bench(5);
   EXPECT_GT(first.nodes, 1000u);
   EXPECT_EQ(run_bench(5).nodes, first.nodes);
}
