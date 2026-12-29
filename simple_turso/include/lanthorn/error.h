// What the library throws and how it reports things that are not errors.
#pragma once

#include <functional>
#include <stdexcept>
#include <string>

namespace lanthorn {

// The caller asked for something that is not possible. Nothing was changed.
class Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// A file is missing, damaged, of an unknown kind or cannot be written. The message begins with its name.
class FileError : public Error {
 public:
  using Error::Error;
};

// Receives warnings, one complete sentence each. Called by the thread that called the library.
using Report = std::function<void(const std::string&)>;

}  // namespace lanthorn
