#pragma once

#include <string>
#include <vector>

namespace ai2048 {

extern const char* const version;

/// Runs the program with the words after its name and returns the exit status: 0 success, 1 a file could not be read
/// or written, 2 wrong use, 3 invalid data, 128 plus the number of the signal after an interrupt.
int run(const std::vector<std::string>& words);

} // namespace ai2048
