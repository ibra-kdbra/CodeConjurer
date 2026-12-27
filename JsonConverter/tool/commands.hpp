#ifndef JSONCONV_COMMANDS_HPP
#define JSONCONV_COMMANDS_HPP

#include "arguments.hpp"

namespace jsonconv {

enum ExitStatus : int {
    success = 0,
    negative = 1,     // invalid data, value not found, or not equal
    wrong_use = 2,
    file_failed = 3,  // a file, or standard input or output, could not be read or written
};

/// Runs the command and reports errors in the data and with files on standard error.
int run(const Arguments& arguments);

}  // namespace jsonconv

#endif
