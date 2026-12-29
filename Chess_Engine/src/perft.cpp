/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include <charconv>
#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "board.hpp"
#include "debug.hpp"
#include "move_gen.hpp"

using std::string;

static constexpr int max_perft_depth = 20;

static const char* usage =
   "Usage: chess_perft [--divide] [<depth>] [<fen>]\n"
   "Count the positions reached after a number of moves.\n"
   "\n"
   "  <depth>        from 0 to 20, asked on the terminal if it isn't given\n"
   "  <fen>          the position, between quotes (default: the starting position,\n"
   "                 which can also be written 'std')\n"
   "  -d, --divide   also print the count for each move\n"
   "  -h, --help     display this message and exit\n"
   "\n"
   "The depth and the fen string can be given in any order.\n";

static std::optional<int> parse_depth(const string& str) {
   int res = 0;
   const auto [end, error] = std::from_chars(str.data(), str.data() + str.size(), res);
   if (error != std::errc{} || end != str.data() + str.size()) return std::nullopt;
   return res;
}

static bool is_valid_depth(int depth) {
   if (depth >= 0 && depth <= max_perft_depth) return true;
   std::cerr << "The depth must be between 0 and " << max_perft_depth << '\n';
   return false;
}

static void timed_perft(Chess::Position& pos, int depth, bool divide) {
   const auto start = std::chrono::steady_clock::now();
   uint64_t nodes = 0;
   if (divide && depth > 0) {
      Chess::MoveList moves;
      Chess::generate_legal_moves(pos, moves);
      for (const Chess::Move m: moves) {
         pos.make(m);
         const uint64_t count = Chess::perft(pos, depth - 1);
         pos.unmake();
         std::cout << Chess::move_to_string(m) << ": " << count << '\n';
         nodes += count;
      }
   }
   else {
      nodes = Chess::perft(pos, depth);
   }
   const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
   std::cout << "Nodes: " << nodes << '\n';
   std::cout << "Calculated in: " << time.count() << "s, or " << time.count() * 1000 << "ms";
   if (time.count() > 0) std::cout << " (" << nodes / time.count() / 1e6 << " million nodes/s)";
   std::cout << std::endl;
}

// A result that couldn't be written, for example on a full disk, isn't a success.
static int finish() {
   std::cout.flush();
   if (std::cout) return 0;
   std::cerr << "Cannot write the result\n";
   return 1;
}

static Chess::Position load(const string& fen) {
   return fen == "std" ? Chess::Position{} : Chess::Position{ fen };
}

static int interactive(bool divide) {
   std::cout << "Enter a fen string (std for standard chess): " << std::flush;
   string line;
   if (!std::getline(std::cin, line)) return 1;
   Chess::Position pos = load(line);

   while (true) {
      std::cout << "Depth (-1 to exit): " << std::flush;
      if (!std::getline(std::cin, line)) break;
      const auto depth = parse_depth(line);
      if (!depth) std::cerr << "This isn't a number\n";
      else if (*depth == -1) break;
      else if (is_valid_depth(*depth)) timed_perft(pos, *depth, divide);
   }
   return finish();
}

int main(int argc, char** argv) {
   bool divide = false;
   std::optional<int> depth;
   std::optional<string> fen;
   for (int i = 1; i < argc; ++i) {
      const string arg = argv[i];
      if (arg == "-h" || arg == "--help") {
         std::cout << usage;
         return finish();
      }
      const auto number = parse_depth(arg);
      if (arg == "-d" || arg == "--divide") divide = true;
      else if (number && !depth) depth = number;
      else if (!number && !fen) fen = arg;
      else {
         std::cerr << "Unexpected argument " << Chess::quote(arg) << "\n\n" << usage;
         return 1;
      }
   }

   try {
      if (!depth && !fen) return interactive(divide);
      if (!depth) {
         std::cerr << "The depth is missing\n\n" << usage;
         return 1;
      }
      if (!is_valid_depth(*depth)) return 1;
      Chess::Position pos = load(fen.value_or("std"));
      timed_perft(pos, *depth, divide);
      return finish();
   }
   catch (const Chess::FenError& e) {
      std::cerr << "Invalid fen string: " << e.what() << '\n';
      return 1;
   }
}
