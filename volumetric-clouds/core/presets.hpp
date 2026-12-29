// Settings with a name: built in, or in a file.
#pragma once

#include <istream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "settings.hpp"

namespace nimbus {

struct Preset {
    const char* name;   // for --preset
    const char* title;  // for the menu
    Settings settings;
};
// The first one has the start values.
std::span<const Preset> builtInPresets();
const Preset* findPreset(std::string_view name);

// Something is wrong in a file; what() names the file, the line and the key.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The text of a preset file: all settings, one `key = value` per line.
std::string writeSettings(const Settings& settings);
// Keys that are missing keep their start value. Unknown keys are reported in `warnings`. Throws FileError.
Settings readSettings(std::istream& in, const std::string& name, std::vector<std::string>& warnings);
Settings readSettingsFile(const std::string& path, std::vector<std::string>& warnings);

// A name of a built-in preset or of a file.
Settings loadPreset(const std::string& nameOrFile, std::vector<std::string>& warnings);

// The name of a height picture as it is kept in the settings: with the whole path, so that it is right in every folder.
// Throws FileError if the name cannot be written into a preset.
std::string terrainName(const std::string& path);

// Writes a new file and puts it in the place of the old one when it is complete. Throws FileError.
void replaceFile(const std::string& path, const std::string& content);

// Where the last settings are kept, or an empty text with the reason in `problem`.
std::string lastSettingsPath(std::string& problem);
// Makes the folder if necessary. Throws FileError.
void saveLastSettings(const std::string& path, const Settings& settings);

}  // namespace nimbus
