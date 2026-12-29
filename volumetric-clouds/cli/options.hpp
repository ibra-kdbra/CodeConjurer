// The command line.
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "settings.hpp"

namespace nimbus {

enum class Renderer { Any, Gpu, Cpu };

struct Options {
    enum class Task { Window, Render, ListPresets, ListSettings, Info, Help, Version };
    Task task = Task::Window;
    std::optional<std::string> preset;
    std::vector<std::pair<Id, double>> changes;  // after the preset
    std::optional<std::string> terrain;
    std::string picture;  // for Task::Render
    std::optional<std::pair<int, int>> size;
    int frames = 1;
    bool isSeries = false;
    double interval = 1.0 / 25;
    Renderer renderer = Renderer::Any;
    int threads = 0;  // 0: as many as the processor has
};

// Throws std::invalid_argument with a message for the user.
Options readOptions(int argc, const char* const* argv);
// The preset or `start`, then the changes. Throws std::runtime_error if a file is wrong.
Settings settingsFrom(const Options& options, const Settings& start, std::vector<std::string>& warnings);
// "cloud%03d.png" and 7 give "cloud007.png". Throws std::invalid_argument if the name does not have exactly one such place.
std::string numbered(const std::string& pattern, int number);

std::string helpText();
std::string presetTable();
std::string settingTable();

}  // namespace nimbus
