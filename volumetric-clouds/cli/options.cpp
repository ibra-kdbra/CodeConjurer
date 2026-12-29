#include "options.hpp"

#include <algorithm>
#include <utility>

#include "image.hpp"
#include "presets.hpp"

namespace nimbus {
namespace {

constexpr int mostThreads = 256;
constexpr int mostFrames = 100000;

[[noreturn]] void wrong(const std::string& what) { throw std::invalid_argument(what); }

int whole(const std::string& name, const std::string& text, int smallest, int largest) {
    const auto value = readNumber(text);
    if (!value || *value < smallest || *value > largest || *value != static_cast<int>(*value))
        wrong(name + " must be a whole number from " + std::to_string(smallest) + " to " + std::to_string(largest) + ", not '" + text + "'");
    return static_cast<int>(*value);
}

std::pair<int, int> readSize(const std::string& text) {
    const std::size_t x = text.find('x');
    const auto side = [&](const std::string& part) -> int {
        const auto value = readNumber(part);
        if (!value || *value < 1 || *value > longestSide || *value != static_cast<int>(*value))
            wrong("--size must look like 1280x720, each side 1 to " + std::to_string(longestSide) + ", not '" + text + "'");
        return static_cast<int>(*value);
    };
    if (x == std::string::npos) side("");
    return {side(text.substr(0, x)), side(text.substr(x + 1))};
}

std::string padded(std::string text, std::size_t width) {
    if (text.size() < width) text.append(width - text.size(), ' ');
    return text;
}

}  // namespace

std::string numbered(const std::string& pattern, int number) {
    std::string result;
    int places = 0;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != '%') {
            result += pattern[i];
            continue;
        }
        std::size_t end = i + 1;
        while (end < pattern.size() && pattern[end] >= '0' && pattern[end] <= '9') ++end;
        const std::string width = pattern.substr(i + 1, end - i - 1);
        if (end == pattern.size() || pattern[end] != 'd' || width.size() > 2 || (!width.empty() && width[0] != '0')) wrong("'" + pattern + "' must contain %d, or %04d for four digits, and no other %");
        const std::string digits = std::to_string(number);
        const std::size_t least = width.empty() ? 1 : static_cast<std::size_t>(std::stoi(width));
        if (digits.size() < least) result.append(least - digits.size(), '0');
        result += digits;
        ++places;
        i = end;
    }
    if (places != 1) wrong("'" + pattern + "' must contain %d exactly once, for the numbers of the pictures");
    return result;
}

Options readOptions(int argc, const char* const* argv) {
    Options options;
    bool hasTask = false;
    const auto setTask = [&](Options::Task task) {
        if (hasTask) wrong("only one of --render, --list-presets, --list-settings, --info, --help and --version is possible");
        hasTask = true;
        options.task = task;
    };
    bool hasInterval = false;
    for (int i = 1; i < argc; ++i) {
        std::string name = argv[i];
        std::optional<std::string> attached;
        if (const std::size_t equals = name.find('='); name.rfind("--", 0) == 0 && equals != std::string::npos) {
            attached = name.substr(equals + 1);
            name.resize(equals);
        }
        const auto value = [&]() -> std::string {
            if (attached) return *std::exchange(attached, std::nullopt);
            if (i + 1 >= argc) wrong("the option " + name + " needs a value");
            return argv[++i];
        };
        const auto change = [&](Id id, const std::string& text) { options.changes.emplace_back(id, readValue(settingOf(id), text)); };
        if (name == "--preset") {
            options.preset = value();
        } else if (name == "--set") {
            const std::string text = value();
            const std::size_t equals = text.find('=');
            if (equals == std::string::npos) wrong("--set needs KEY=VALUE, not '" + text + "'");
            const Setting* setting = findSetting(text.substr(0, equals));
            if (!setting) wrong("there is no setting '" + text.substr(0, equals) + "' (--list-settings shows all)");
            change(setting->id, text.substr(equals + 1));
        } else if (name == "--terrain") {
            options.terrain = value();
        } else if (name == "--render") {
            options.picture = value();
            setTask(Options::Task::Render);
        } else if (name == "--size") {
            options.size = readSize(value());
        } else if (name == "--time") {
            change(Id::Time, value());
        } else if (name == "--seed") {
            change(Id::Seed, value());
        } else if (name == "--frames") {
            options.frames = whole(name, value(), 1, mostFrames);
            options.isSeries = true;
        } else if (name == "--interval") {
            const std::string text = value();
            const auto seconds = readNumber(text);
            if (!seconds || *seconds < 0 || *seconds > 3600) wrong("--interval must be 0 to 3600 seconds, not '" + text + "'");
            options.interval = *seconds;
            hasInterval = true;
        } else if (name == "--renderer") {
            const std::string text = value();
            if (text != "gpu" && text != "cpu") wrong("--renderer must be gpu or cpu, not '" + text + "'");
            options.renderer = text == "gpu" ? Renderer::Gpu : Renderer::Cpu;
        } else if (name == "--threads") {
            options.threads = whole(name, value(), 1, mostThreads);
        } else if (name == "--list-presets") {
            setTask(Options::Task::ListPresets);
        } else if (name == "--list-settings") {
            setTask(Options::Task::ListSettings);
        } else if (name == "--info") {
            setTask(Options::Task::Info);
        } else if (name == "--help") {
            setTask(Options::Task::Help);
        } else if (name == "--version") {
            setTask(Options::Task::Version);
        } else {
            wrong(name.rfind('-', 0) == 0 ? "unknown option " + name : "unexpected argument '" + name + "'");
        }
        if (attached) wrong("the option " + name + " has no value");
    }
    if (options.task == Options::Task::Render) {
        formatOf(options.picture);
        if (options.isSeries) numbered(options.picture, 0);
    } else if (options.isSeries) {
        wrong("--frames needs --render");
    }
    if (hasInterval && !options.isSeries) wrong("--interval needs --frames");
    if (options.task == Options::Task::Window && options.renderer == Renderer::Cpu) wrong("the window needs the graphics card; --renderer cpu works with --render");
    if (options.size && options.task == Options::Task::Window && (options.size->first < 640 || options.size->second < 480)) wrong("the window must have at least 640x480 pixels");
    return options;
}

Settings settingsFrom(const Options& options, const Settings& start, std::vector<std::string>& warnings) {
    Settings settings = options.preset ? loadPreset(*options.preset, warnings) : start;
    for (const auto& [id, value] : options.changes) settings.set(id, value);
    if (options.terrain) settings.terrainFile = terrainName(*options.terrain);
    return settings;
}

std::string helpText() {
    return R"(Usage: volumetric-clouds [options]

Clouds over a landscape, calculated live. Without --render a window opens; F1
shows there how to fly.

  --preset NAME       start with a built-in preset or with a preset file
  --set KEY=VALUE     change a setting, after the preset; can be repeated
  --terrain FILE      hills from a grey picture (PGM with 8 or 16 bits)
  --seed N            for clouds, hills and stars
  --time SECONDS      moment of the movement of the clouds
  --size WxH          of the window or the picture, default 1280x720
  --render FILE       draw one picture and end. The name ends with
                      )" + possibleEndings() + R"(
                      (.pfm holds linear light as floating point numbers)
  --frames N          with --render: N pictures, the name contains %d or %04d
  --interval SECONDS  time between two of them, default 0.04
  --renderer R        gpu or cpu; default for --render: gpu if it is possible
  --threads N         for the processor, default: all it has
  --list-presets      the built-in presets
  --list-settings     all settings with start value and range
  --info              what the graphics card can do and if that is enough
  --help, --version

Status: 0 normal end, 1 no display, OpenGL too old or not enough memory, 2
wrong use, wrong values, a file that cannot be read or written.
)";
}

std::string presetTable() {
    std::string table;
    for (const Preset& p : builtInPresets()) table += padded(p.name, 16) + p.title + "\n";
    return table;
}

std::string settingTable() {
    std::string table = padded("key", 28) + padded("start", 10) + padded("smallest", 10) + padded("largest", 12) + "meaning\n";
    for (const Setting& s : allSettings()) {
        const std::string unit = *s.unit ? std::string(" [") + s.unit + "]" : "";
        table += padded(s.key, 28) + padded(writeNumber(s.start), 10) + padded(writeNumber(s.smallest), 10) + padded(writeNumber(s.largest), 12) + s.name + unit + ": " + s.help + "\n";
    }
    return table;
}

}  // namespace nimbus
