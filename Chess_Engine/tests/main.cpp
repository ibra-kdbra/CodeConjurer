#include <cstdlib>
#include <iostream>
#include <string>

#include <gtest/gtest.h>

#include "test_utils.hpp"

bool extended_tests = false;

int main(int argc, char** argv) {
   testing::InitGoogleTest(&argc, argv);
   for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "-e" || arg == "--extended") {
         extended_tests = true;
         continue;
      }
      std::cout << "Usage: chess_tests [-e|--extended] [--gtest_...]\n"
                << "\t-h, --help display this message and exit\n"
                << "\t-e, --extended run deeper perft tests (takes more time)\n";
      return arg == "-h" || arg == "--help" ? EXIT_SUCCESS : EXIT_FAILURE;
   }
   return RUN_ALL_TESTS();
}
