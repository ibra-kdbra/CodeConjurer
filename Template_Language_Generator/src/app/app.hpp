// The program from the command line to the exit status.
#pragma once

#include <string>
#include <vector>

namespace cgen {

// Returns the exit status: 0 done, 1 not created, 2 wrong use.
int run(const std::vector<std::string>& arguments);

}  // namespace cgen
