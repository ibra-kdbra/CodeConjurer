#pragma once

#include "interface.h"

namespace snake {

enum class WindowResult {
    done,
    no_display ///< a message was written
};

/// Shows the interface in a window until the player ends the program or closes the window.
WindowResult run_window(Interface& interface);

} // namespace snake
