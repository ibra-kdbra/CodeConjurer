#pragma once

#include <cstdint>
#include <system_error>

namespace proc {

// Sends a signal to the process with this number, but only if it is still the one that started at `start_ticks`.
// Otherwise the result is "no such process" and nothing is sent.
std::error_code send_signal(std::uint64_t number, std::uint64_t start_ticks, int signal);

}  // namespace proc
