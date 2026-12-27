#include "options.h"

#include <limits>
#include <map>

namespace pong {

std::optional<std::uint64_t> parseWhole(const std::string& text, std::uint64_t low, std::uint64_t high) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value >= low && value <= high ? std::optional<std::uint64_t>(value) : std::nullopt;
}

std::string printable(const std::string& text, std::size_t longest) {
    const auto byte = [&text](std::size_t i) { return i < text.size() ? static_cast<unsigned char>(text[i]) : 0u; };
    std::string result;
    std::size_t i = 0;
    // Characters outside ASCII stay whole, also at the end. In UTF-8 all bytes but their first are 0x80 to 0xBF.
    for (; i < text.size() && (i < longest || (byte(i) & 0xC0u) == 0x80u); ++i) {
        const bool isLongControl = byte(i) == 0xC2 && byte(i + 1) >= 0x80 && byte(i + 1) < 0xA0; // U+0080 to U+009F
        i += isLongControl ? 1 : 0;
        result += byte(i) < 0x20 || byte(i) == 0x7F || isLongControl ? '?' : text[i];
    }
    return i < text.size() ? result + "..." : result;
}

ParsedOptions parseOptions(const std::vector<std::string>& arguments) {
    ParsedOptions result;
    Options& options = result.options;
    std::optional<Control> control;
    bool hasController = false;

    const auto fail = [&](const std::string& message) {
        result.error = message;
        return result;
    };
    const std::map<std::string, Control> controls{
        {"mouse", Control::Mouse}, {"keyboard", Control::Keyboard}, {"joystick", Control::Joystick}};
    const std::map<std::string, Level> levels{{"easy", Level::Easy}, {"normal", Level::Normal}, {"hard", Level::Hard}};

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        std::string name = arguments[i];
        if (const auto found = controls.find(name); found != controls.end()) {
            if (control) {
                return fail("more than one control: \"" + name + "\"");
            }
            control = found->second;
            continue;
        }
        if (name.rfind("--", 0) != 0) {
            return fail("unknown argument \"" + printable(name) + "\"");
        }

        std::optional<std::string> attached;
        if (const auto equals = name.find('='); equals != std::string::npos) {
            attached = name.substr(equals + 1);
            name.resize(equals);
        }

        // Options without a value.
        const bool isSwitch = name == "--two-players" || name == "--fullscreen" || name == "--mute" ||
                              name == "--list-joysticks" || name == "--help" || name == "--version";
        if (isSwitch) {
            if (attached) {
                return fail(name + " takes no value");
            }
            if (name == "--two-players") {
                options.game.twoPlayers = true;
            } else if (name == "--fullscreen") {
                options.game.fullScreen = true;
            } else if (name == "--mute") {
                options.game.sound = false;
            } else {
                options.task = name == "--help"      ? Task::Help
                               : name == "--version" ? Task::Version
                                                     : Task::ListControllers;
                if (options.task != Task::ListControllers) {
                    return result; // whatever follows does not matter any more
                }
            }
            continue;
        }

        // Options with a value.
        if (name != "--level" && name != "--points" && name != "--seed" && name != "--joystick" &&
            name != "--simulate") {
            return fail("unknown option \"" + printable(name) + "\"");
        }
        if (!attached) {
            if (i + 1 == arguments.size()) {
                return fail(name + " needs a value");
            }
            attached = arguments[++i];
        }
        const std::string& value = *attached;
        if (name == "--level") {
            const auto found = levels.find(value);
            if (found == levels.end()) {
                return fail("--level needs easy, normal or hard, not \"" + printable(value) + "\"");
            }
            options.game.level = found->second;
        } else if (name == "--points") {
            const auto number = parseWhole(value, 1, kMostPoints);
            if (!number) {
                return fail("--points needs a whole number from 1 to 99, not \"" + printable(value) + "\"");
            }
            options.game.points = static_cast<int>(*number);
        } else if (name == "--seed") {
            const auto number = parseWhole(value, 0, std::numeric_limits<std::uint64_t>::max());
            if (!number) {
                return fail("--seed needs a whole number from 0 to 18446744073709551615, not \"" + printable(value) +
                            "\"");
            }
            options.game.seed = *number;
            options.hasSeed = true;
        } else if (name == "--joystick") {
            const auto number = parseWhole(value, 0, 999);
            if (!number) {
                return fail("--joystick needs a whole number from 0 to 999, not \"" + printable(value) + "\"");
            }
            options.controller = static_cast<int>(*number);
            hasController = true;
        } else {
            if (value.empty()) {
                return fail("--simulate needs the name of a file");
            }
            options.simulation = value;
        }
    }

    if (hasController && control && *control != Control::Joystick) {
        return fail("--joystick does not go together with the control \"" +
                    std::string(*control == Control::Mouse ? "mouse" : "keyboard") + "\"");
    }
    options.game.control = control.value_or(hasController ? Control::Joystick : Control::Mouse);
    if (options.task == Task::ListControllers && !options.simulation.empty()) {
        return fail("--list-joysticks does not go together with --simulate");
    }
    if (!options.simulation.empty()) {
        options.task = Task::Simulate;
    }
    return result;
}

std::string usage() {
    return R"(Usage: pong [mouse|keyboard|joystick] [options]

Table tennis against the computer or for two players. The first word selects
what moves the right paddle; without it that is the mouse.

  --two-players     left paddle with W and S instead of the computer
  --level LEVEL     strength of the computer: easy, normal (default) or hard
  --points N        points to win, 1 to 99 (default 5)
  --fullscreen      start with the full screen
  --mute            start without sound
  --seed N          the same serves and the same computer player every time
  --list-joysticks  number and name of every controller
  --joystick N      play with this controller (default 0)
  --simulate FILE   play the commands of a file without window and sound,
                    - reads standard input
  --help, --version

Keys: space serves, P pauses, M switches the sound, F11 the full screen,
Escape ends the program.

Exit status: 0 normal end, 1 no display, no controller or a file cannot be
read, 2 wrong use, 3 faulty line in a simulation file.
)";
}

} // namespace pong
