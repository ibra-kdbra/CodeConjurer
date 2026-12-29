// The two kinds of failure a program reports: exit status 1 and 2.
#pragma once
#include <stdexcept>
#include <string>

namespace kit {

// Something outside went wrong: display, driver, shader, file.
struct Error : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// The command line is wrong.
struct UsageError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

}  // namespace kit
