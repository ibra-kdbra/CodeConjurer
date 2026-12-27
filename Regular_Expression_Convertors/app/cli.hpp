#pragma once

#include <iosfwd>
#include <string>
#include <vector>

/// Exit status of the program.
enum Status {
    success = 0,       ///< converted, every word accepted, or equivalent
    negative = 1,      ///< at least one word not accepted, or not equivalent
    wrong_input = 2,   ///< wrong usage or malformed expression
    not_possible = 3,  ///< a limit was reached, or a file could not be read or written
};

/// The whole program without its connection to the operating system. `terminal` tells whether a person is typing the
/// input, in which case prompts are written to `err`.
int run_program(const std::vector<std::string>& arguments, std::istream& in, std::ostream& out, std::ostream& err,
                bool terminal);
