#include <exception>
#include <iostream>
#include <string>

#include "uci.hpp"

// The exit code of a single command: also an answer that couldn't be written, for example on a full disk, is an error.
static int exit_code(bool errors) {
   if (std::cout.flush()) return errors ? 1 : 0;
   std::cerr << "chess_uci: cannot write the answer\n";
   return 1;
}

static int run(int argc, char** argv) {
   std::ios::sync_with_stdio(false);
   // By default, reading from cin flushes cout. That would happen without any lock
   // while the search thread is writing, and lines would be lost or sent twice.
   std::cin.tie(nullptr);

   // Interfaces wait for each line: never leave one in the buffer
   Chess::Uci uci{ [](const std::string& line) { std::cout << line << std::endl; } };

   if (argc == 1) {
      uci.loop(std::cin);
      return 0;
   }

   const std::string first = argv[1];
   if (first == "-h" || first == "--help") {
      std::cout << "Usage: chess_uci [command]\n\n"
                << "Without argument, speak the UCI protocol on the standard input and output:\n"
                << "add this program as an engine in a chess interface to play against it.\n"
                << "With arguments, execute a single command, for example: chess_uci bench 10\n\n";
      uci.execute("help");
      return exit_code(false);
   }
   std::string command = first;
   for (int i = 2; i < argc; ++i) command += std::string(" ") + argv[i];
   uci.execute(command);
   uci.finish();
   return exit_code(uci.had_errors());
}

int main(int argc, char** argv) {
   try {
      return run(argc, argv);
   }
   catch (const std::exception& e) {
      // Not even enough memory to start
      std::cerr << "chess_uci: " << e.what() << '\n';
      return 1;
   }
}
