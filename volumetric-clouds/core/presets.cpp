#include "presets.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <set>
#include <system_error>
#include <utility>

#include "newfile.hpp"

namespace nimbus {
namespace {

constexpr int fileVersion = 1;
constexpr std::size_t longestLine = 4096;

Settings with(std::initializer_list<std::pair<Id, double>> values) {
    Settings settings;
    for (const auto& [id, value] : values) settings.set(id, value);
    return settings;
}

std::vector<Preset> makePresets() {
    using enum Id;
    std::vector<Preset> presets;
    presets.push_back({"fair-weather", "Fair weather", Settings()});
    presets.push_back({"dusk", "Single cumulus at dusk", with({{Coverage, 0.85}, {VolumeWidth, 2.4}, {VolumeDepth, 2}, {VolumeHeight, 1.1}, {VolumeY, 0.35}, {Softness, 0.45},
        {Roundness, 0.35}, {Erosion, 0.45}, {SunElevation, 1.5}, {SunAzimuth, 150}, {ShapeScale, 0.45}, {Seed, 5}, {CameraYaw, 180}, {CameraPitch, 8}, {Exposure, 1.2},
        {MinimumLight, 0.05}, {Ambient, 1.2}, {TerrainHeight, 1}})});
    presets.push_back({"closed-layer", "Closed layer at sunset", with({{Coverage, 0.85}, {VolumeWidth, 24}, {VolumeDepth, 24}, {VolumeHeight, 0.9}, {VolumeY, 1.1}, {VolumeZ, -4}, {Softness, 0.12},
        {Roundness, 0.8}, {Density, 0.15}, {Absorption, 0.3}, {Ambient, 0.25}, {SunElevation, 0.8}, {SunAzimuth, 188}, {ShapeScale, 0.32}, {Exposure, 1.1}, {CameraPitch, 9}, {Seed, 3}, {MinimumLight, 0.1},
        {Steps, 160}, {Scattering, 0.6}})});
    presets.push_back({"thunderstorm", "Thunderstorm", with({{Coverage, 0.92}, {VolumeWidth, 16}, {VolumeDepth, 12}, {VolumeHeight, 3.2}, {VolumeY, 1.5}, {VolumeZ, -4}, {Softness, 0.3},
        {Roundness, 0.25}, {Density, 3}, {Albedo, 0.85}, {SunElevation, 12}, {Ambient, 0.35}, {SunAzimuth, 95}, {ShapeScale, 0.22}, {DetailScale, 1.4}, {Erosion, 0.5}, {Exposure, -0.2},
        {CameraPitch, 14}, {Absorption, 2}, {Scattering, 0.2}, {MinimumLight, 0}, {WindSpeed, 0.05}, {WindDetailSpeed, 0.08}, {Seed, 8}, {CameraView, 60}, {Steps, 160}})});
    presets.push_back({"veil", "Thin veil", with({{Coverage, 0.8}, {VolumeWidth, 14}, {VolumeDepth, 14}, {VolumeHeight, 0.25}, {VolumeY, 1.6}, {VolumeZ, -3}, {Density, 0.015}, {Roundness, 0},
        {Erosion, 0.75}, {Softness, 0.3}, {SunElevation, 24}, {SunAzimuth, 172}, {ShapeScale, 0.12}, {DetailScale, 1.1}, {CameraPitch, 17}, {CameraView, 60}, {Forward, 0.8}, {Seed, 12},
        {Exposure, -0.3}})});
    presets.push_back({"night", "Night with stars", with({{Coverage, 0.5}, {VolumeWidth, 9}, {VolumeDepth, 9}, {VolumeHeight, 0.9}, {VolumeY, 1}, {VolumeZ, -3}, {SunElevation, -24}, {SunAzimuth, 185},
        {Density, 0.7}, {ShapeScale, 0.3}, {Exposure, 5.5}, {CameraPitch, 16}, {CameraView, 60}, {Seed, 7}, {Stars, 0.6}, {Ambient, 2.5}})});
    return presets;
}

FileError errorAt(const std::string& file, int line, const std::string& what) { return FileError(file + ":" + std::to_string(line) + ": " + what); }

std::string trimmed(const std::string& text) {
    const std::size_t from = text.find_first_not_of(" \t\r");
    if (from == std::string::npos) return "";
    return text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

FileError systemError(const std::string& path) { return FileError(path + ": " + std::strerror(errno)); }

}  // namespace

std::span<const Preset> builtInPresets() {
    static const std::vector<Preset> presets = makePresets();
    return presets;
}

const Preset* findPreset(std::string_view name) {
    for (const Preset& p : builtInPresets())
        if (name == p.name) return &p;
    return nullptr;
}

std::string writeSettings(const Settings& settings) {
    std::string text = "# volumetric-clouds: a preset\nversion = " + std::to_string(fileVersion) + "\n";
    const char* group = "";
    for (const Setting& s : allSettings()) {
        if (std::string_view(group) != s.group) text += std::string("\n# ") + (group = s.group) + "\n";
        text += std::string(s.key) + " = " + writeNumber(settings[s.id]) + "\n";
    }
    if (!settings.terrainFile.empty()) text += "terrain.file = " + settings.terrainFile + "\n";
    return text;
}

Settings readSettings(std::istream& in, const std::string& name, std::vector<std::string>& warnings) {
    Settings settings;
    std::set<std::string> seen;
    std::vector<std::string> unknown;
    int number = 0;
    std::string line;
    const auto take = [&] {
        ++number;
        // A comment has its own line or follows after a space; the name of a file may contain the character.
        std::string text = trimmed(line);
        line.clear();
        if (text.empty() || text[0] == '#') return;
        const std::size_t equals = text.find('=');
        if (equals == std::string::npos) throw errorAt(name, number, "expected: key = value");
        const std::string key = trimmed(text.substr(0, equals));
        std::string value = trimmed(text.substr(equals + 1));
        if (key != "terrain.file") value = trimmed(value.substr(0, value.find('#')));
        if (seen.empty() && key != "version") throw errorAt(name, number, "this is not a preset, the first key must be 'version'");
        if (!seen.insert(key).second) throw errorAt(name, number, "'" + key + "' appears twice");
        if (key == "version") {
            const auto version = readNumber(value);
            if (!version || *version != fileVersion) throw errorAt(name, number, "version '" + value + "' is not known, only " + std::to_string(fileVersion));
        } else if (key == "terrain.file") {
            settings.terrainFile = value;
        } else if (const Setting* setting = findSetting(key)) {
            try {
                settings.set(setting->id, readValue(*setting, value));
            } catch (const std::invalid_argument& error) {
                throw errorAt(name, number, error.what());
            }
        } else {
            if (unknown.size() < 20) unknown.push_back(name + ":" + std::to_string(number) + ": unknown key '" + key + "' is ignored");
        }
    };
    // Not getline: a file without line ends must not fill the memory.
    for (int c = in.get(); c != EOF; c = in.get()) {
        if (c == '\n') {
            take();
        } else {
            if (line.size() == longestLine) throw errorAt(name, number + 1, "the line is longer than " + std::to_string(longestLine) + " characters");
            line += static_cast<char>(c);
        }
    }
    if (in.bad()) throw FileError(name + ": cannot be read");
    take();
    if (seen.empty()) throw FileError(name + ": is empty, it is not a preset");
    warnings.insert(warnings.end(), unknown.begin(), unknown.end());
    return settings;
}

Settings readSettingsFile(const std::string& path, std::vector<std::string>& warnings) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) throw systemError(path);
    if (S_ISDIR(info.st_mode)) throw FileError(path + ": is a folder");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw systemError(path);
    return readSettings(in, path, warnings);
}

Settings loadPreset(const std::string& nameOrFile, std::vector<std::string>& warnings) {
    if (const Preset* preset = findPreset(nameOrFile)) return preset->settings;
    struct stat info {};
    if (nameOrFile.find('/') == std::string::npos && ::stat(nameOrFile.c_str(), &info) != 0)
        throw FileError("there is neither a preset nor a file with the name '" + nameOrFile + "' (--list-presets shows the presets)");
    return readSettingsFile(nameOrFile, warnings);
}

std::string terrainName(const std::string& path) {
    std::error_code error;
    const std::string whole = std::filesystem::absolute(path, error).lexically_normal().string();
    const bool isClean = std::none_of(whole.begin(), whole.end(), [](char c) { return static_cast<unsigned char>(c) < ' '; });
    if (path.empty() || error || !isClean || trimmed(whole) != whole || whole.size() > longestLine - 20)
        throw FileError("'" + path + "' is not possible as the name of a terrain file");
    return whole;
}

void replaceFile(const std::string& path, const std::string& content) {
    std::error_code error;
    if (std::filesystem::exists(path, error) && !std::filesystem::is_regular_file(path, error)) throw FileError(path + ": is not a normal file");
    try {
        NewFile file(path);
        file.write(content.data(), content.size());
        file.commit();
    } catch (const std::system_error& problem) {
        throw FileError(path + ": " + problem.code().message());
    }
}

std::string lastSettingsPath(std::string& problem) {
    const char* config = std::getenv("XDG_CONFIG_HOME");
    // The specification of these folders says that a relative path does not count.
    if (config && config[0] == '/') return std::string(config) + "/volumetric-clouds/last.preset";
    const char* home = std::getenv("HOME");
    if (home && home[0] == '/') return std::string(home) + "/.config/volumetric-clouds/last.preset";
    problem = "HOME is not set, so the last settings are neither read nor kept";
    return "";
}

void saveLastSettings(const std::string& path, const Settings& settings) {
    const std::filesystem::path folder = std::filesystem::path(path).parent_path();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) throw FileError(folder.string() + ": " + error.message());
    replaceFile(path, writeSettings(settings));
}

}  // namespace nimbus
