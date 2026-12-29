#pragma once

#include <cstdint>

namespace vitefa {

// Waiting and time limits use the monotonic time; the wall time only gets into stored and shown time stamps.
class Clock {
 public:
  virtual ~Clock() = default;
  virtual std::int64_t monotonic() = 0;  // milliseconds
  virtual std::int64_t wall() = 0;       // milliseconds since 1970, UTC
  static Clock& system();
};

}  // namespace vitefa
