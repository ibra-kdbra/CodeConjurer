// The command line.
#pragma once

#include <optional>
#include <stdexcept>
#include <string>

namespace marble {

struct Options {
    std::optional<int> level;
    std::string levelFile;
    bool practice = false;
    int width = 0;             // 0: usual size
    int height = 0;
    bool fullScreen = false;
    std::optional<int> scale;  // picture resolution in percent
    bool mute = false;
    std::string data;          // folder for records and settings
    std::string record;
    std::string replay;
    bool headless = false;
    std::string render;
    std::optional<double> time;
    bool listLevels = false;
    bool check = false;
    std::string runs;          // folder with a run for each level, for --check
    bool help = false;
    bool version = false;
};

class UsageError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Throws UsageError for unknown options, missing or bad arguments and combinations without a meaning.
Options readOptions(int count, const char* const* words);
std::string helpText();

}  // namespace marble
