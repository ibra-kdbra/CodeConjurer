// The two ways in which a run can fail.
#pragma once

#include <stdexcept>
#include <string>

namespace cgen {

// The command line or the settings file is wrong; nothing has been tried (exit status 2).
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The project was not created (exit status 1).
class Failure : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

}  // namespace cgen
