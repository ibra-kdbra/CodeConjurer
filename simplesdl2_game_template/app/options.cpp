#include "options.hpp"

namespace muster {
namespace {

constexpr int smallestWindow = 100;
constexpr int largestWindow = 8192;

std::optional<std::pair<std::string, std::string>> splitSize(const std::string& text) {
    const std::size_t x = text.find('x');
    if (x == std::string::npos) return std::nullopt;
    return std::pair{text.substr(0, x), text.substr(x + 1)};
}

}  // namespace

Options readOptions(int argc, const char* const* argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        std::string name = argv[i];
        std::optional<std::string> attached;
        if (const std::size_t equals = name.find('='); name.rfind("--", 0) == 0 && equals != std::string::npos) {
            attached = name.substr(equals + 1);
            name.resize(equals);
        }
        const auto value = [&]() -> std::string {
            if (attached) return *attached;
            if (i + 1 >= argc) throw std::invalid_argument("the option " + name + " needs a value");
            return argv[++i];
        };
        const auto whole = [&](int smallest, int largest) {
            const std::string text = value();
            const auto number = readInteger(text, smallest, largest);
            if (!number) throw std::invalid_argument(name + " must be a whole number from " + std::to_string(smallest) + " to " + std::to_string(largest) + ", not '" + text + "'");
            return *number;
        };
        const auto flag = [&](bool& target) {
            if (attached) throw std::invalid_argument("the option " + name + " has no value");
            target = true;
        };
        if (name == "--map") {
            options.map = value();
        } else if (name == "--script") {
            options.script = value();
        } else if (name == "--units") {
            options.units = whole(0, static_cast<int>(World::mostUnits));
        } else if (name == "--seed") {
            options.seed = static_cast<unsigned>(whole(0, 2147483647));
        } else if (name == "--size") {
            const std::string text = value();
            const auto parts = splitSize(text);
            const auto width = parts ? readInteger(parts->first, smallestWindow, largestWindow) : std::nullopt;
            const auto height = parts ? readInteger(parts->second, smallestWindow, largestWindow) : std::nullopt;
            if (!width || !height) throw std::invalid_argument("--size must look like 1000x800, each side 100 to 8192, not '" + text + "'");
            options.width = *width;
            options.height = *height;
            options.sizeIsGiven = true;
        } else if (name == "--world") {
            const std::string text = value();
            const auto parts = splitSize(text);
            const auto width = parts ? readNumber(parts->first) : std::nullopt;
            const auto height = parts ? readNumber(parts->second) : std::nullopt;
            const auto isSide = [](std::optional<double> v) { return v && *v >= World::smallestSide && *v <= World::largestSide; };
            if (!isSide(width) || !isSide(height)) throw std::invalid_argument("--world must look like 3000x2000, each side 100 to 20000, not '" + text + "'");
            options.world = {*width, *height};
        } else if (name == "--drag-units") {
            flag(options.dragUnits);
        } else if (name == "--headless") {
            flag(options.headless);
        } else if (name == "--help") {
            flag(options.help);
        } else if (name == "--version") {
            flag(options.version);
        } else {
            throw std::invalid_argument(name.rfind('-', 0) == 0 ? "unknown option " + name : "unexpected argument '" + name + "'");
        }
    }
    if (options.headless && !options.script && !options.help && !options.version) throw std::invalid_argument("--headless needs --script FILE");
    return options;
}

std::string helpText(const std::string& program) {
    return "Usage: " + program + R"( [options]

Square units that are selected with the mouse and find their way around each
other. F1 shows the keys in the window.

  --map FILE      start with a map
  --units N       start with N units at random places (0 to 2000)
  --seed N        for the random places, default 1
  --size WxH      size of the window, default 1000x1000
  --world WxH     size of the world if the map does not say it, default 1000x1000
  --drag-units    dragging a unit moves it, also without Alt
  --script FILE   carry out the commands of a file
  --headless      no window; needs --script
  --help          this text
  --version       the version

Status: 0 normal end, 1 no window possible or a script expected something else,
2 wrong use, wrong map or wrong script.
)";
}

}  // namespace muster
