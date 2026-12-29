// The command line.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "chess3d/play/session.hpp"

namespace app {

enum class Mode { Window, Screenshot, Headless, Help, Version };
enum class Picture { Low, Normal, High };

struct Options {
    Mode mode = Mode::Window;

    // the window
    play::Side side = play::Side::Ask;
    bool sideGiven = false;
    bool twoPlayers = false;
    std::optional<int> level;
    std::optional<double> seconds;
    std::optional<chess::Position> position;
    std::optional<std::string> open;
    std::optional<unsigned long long> seed;
    std::optional<std::pair<int, int>> size;
    bool fullscreen = false;
    Picture quality = Picture::Normal;
    bool animate = true;
    std::string screenshot;
    bool screenshotPng = true;
    bool verbose = false;

    // without a display
    std::string command;
    std::string argument;  // the depth of perft, the file of check and icon
    std::optional<int> depth;
    bool divide = false;
};

/// Reads the arguments after the name of the program. False with one line in `error` if something is wrong.
bool parseOptions(const std::vector<std::string>& arguments, Options& options, std::string& error);

std::string helpText();
std::string versionText();

}  // namespace app
