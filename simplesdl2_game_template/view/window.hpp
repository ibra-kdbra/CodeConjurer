// The window: events become inputs, time becomes steps, and the painter draws.
#pragma once

#include <atomic>
#include <optional>
#include <string>

#include "commander.hpp"
#include "look.hpp"
#include "script.hpp"

namespace muster {

struct WindowSettings {
    std::string title = "game";
    int width = 1000;
    int height = 1000;
    bool shrinkToScreen = true;  // if the screen is smaller
};

// Starts the video part of SDL. Throws std::runtime_error with the message of SDL if there is no screen.
class Screen {
public:
    Screen();
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;
};

// The size that the window will get; needs a Screen.
WindowSettings fitToScreen(WindowSettings settings);

// Runs until the user closes the window, `stop` is set or the script wants to end. The script may be null. Returns the
// status for the program. Throws std::runtime_error if there can be no window.
int runWindow(Commander& commander, const Looks& looks, const WindowSettings& settings, const Script* script,
              const std::atomic<bool>& stop);

}  // namespace muster
