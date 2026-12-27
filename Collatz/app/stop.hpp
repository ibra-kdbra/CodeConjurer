#pragma once

#include <atomic>

namespace app {

// Set by Ctrl-C. A second Ctrl-C ends the program at once.
const std::atomic<bool>& stop_flag() noexcept;
void install_signal_handlers();

}  // namespace app
