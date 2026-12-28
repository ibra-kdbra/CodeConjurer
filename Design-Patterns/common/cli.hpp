#pragma once

#include "lesson.hpp"

#include <iosfwd>
#include <string>
#include <vector>

namespace patterns {

/// Exit status of the program.
enum Status : int {
    status_ok = 0,
    status_failed = 1,  ///< wrong input of an example, or the output could not be written
    status_usage = 2,   ///< wrong command line
};

/// The whole program without main(): `arguments` are those after the name of the program.
/// Throws nothing; errors go to `err` as one message.
int run_program(const Catalogue& catalogue, const std::vector<std::string>& arguments, Console console,
                std::ostream& err);

/// The number of insertions, deletions, replacements and swaps of neighbours that lead from one word to the other.
std::size_t distance(const std::string& a, const std::string& b);

}  // namespace patterns
