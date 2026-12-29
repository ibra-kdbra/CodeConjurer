#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitefa {

// The numbers are the exit statuses of the program and travel in answers of the server.
enum class Status : std::uint8_t {
  ok = 0,
  refused = 1,
  usage = 2,
  missing = 3,
  conflict = 4,
  unreachable = 5,
  denied = 6,
};

class Error : public std::runtime_error {
 public:
  Error(Status status, const std::string& text) : std::runtime_error(text), status_(status) {}
  Status status() const { return status_; }

 private:
  Status status_;
};

}  // namespace vitefa
