// The options of the command line.
#pragma once

#include <optional>
#include <stdexcept>
#include <string>

#include "muster/map.hpp"

namespace muster {

struct Options {
    std::optional<std::string> map;
    std::optional<std::string> script;
    int units = 0;
    unsigned seed = 1;
    int width = 1000;  // of the window
    int height = 1000;
    bool sizeIsGiven = false;
    WorldSize world;
    bool dragUnits = false;
    bool headless = false;
    bool help = false;
    bool version = false;
};

// Throws std::invalid_argument with a message for the user.
Options readOptions(int argc, const char* const* argv);
std::string helpText(const std::string& program);

}  // namespace muster
