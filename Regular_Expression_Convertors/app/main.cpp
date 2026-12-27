#include <iostream>

#include "cli.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
static bool input_is_terminal() { return isatty(STDIN_FILENO) != 0; }
#elif defined(_WIN32)
#include <io.h>
static bool input_is_terminal() { return _isatty(0) != 0; }
#else
static bool input_is_terminal() { return false; }
#endif

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    return run_program({argv + (argc > 0 ? 1 : 0), argv + argc}, std::cin, std::cout, std::cerr, input_is_terminal());
}
