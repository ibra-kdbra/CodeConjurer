// The two kinds of failure, and the exit status that belongs to each.
#pragma once

#include <stdexcept>

namespace algo {

enum Status { kSolved = 0, kNoSolution = 1, kWrongInput = 2, kFailure = 3 };

// Wrong use or invalid input: status 2.
struct InputError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A file that cannot be read, output that cannot be written: status 3.
struct FileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

} // namespace algo
