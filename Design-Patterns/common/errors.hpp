#pragma once

#include <stdexcept>

namespace patterns {

/// The input of an example is wrong, for instance an expression that cannot be read.
/// The program ends with status 1.
struct InputError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// The command line itself is wrong. The program ends with status 2.
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}  // namespace patterns
