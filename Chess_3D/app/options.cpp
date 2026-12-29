#include "options.hpp"

#include <algorithm>

#include "chess3d/base/numbers.hpp"

namespace app {

namespace {

/// Shortens and cleans what the user has written, so that a message is always one line.
std::string shown(const std::string& text) {
    std::string result = "'";
    for (std::size_t i = 0; i < text.size() && i < 60; ++i) result += static_cast<unsigned char>(text[i]) < 32 || text[i] == 127 ? '?' : text[i];
    return result + (text.size() > 60 ? "...'" : "'");
}

struct Rule {
    const char* name;
    bool takesValue;
    const char* commands;  // the headless commands that know the option; "" for none
    bool window;           // may be used for the window
};

constexpr Rule rules[] = {
    {"--side", true, "play", true},
    {"--two-players", false, "", true},
    {"--level", true, "bestmove play", true},
    {"--time", true, "bestmove play", true},
    {"--fen", true, "perft moves bestmove play", true},
    {"--open", true, "", true},
    {"--seed", true, "bestmove play", true},
    {"--size", true, "", true},
    {"--fullscreen", false, "", true},
    {"--quality", true, "", true},
    {"--no-animation", false, "", true},
    {"--screenshot", true, "", true},
    {"--verbose", false, "", true},
    {"--depth", true, "bestmove play", false},
    {"--divide", false, "perft", false},
};

struct Command {
    const char* name;
    const char* argument;  // what has to follow, "" for nothing
};

constexpr Command commands[] = {
    {"perft", "a depth from 0 to 20"}, {"moves", ""},    {"bestmove", ""},
    {"play", ""},                      {"check", "a .pgn file"}, {"selftest", ""},
    {"icon", "a file for the picture"},
};

bool contains(const std::string& words, const std::string& word) { return (" " + words + " ").find(" " + word + " ") != std::string::npos; }

bool endsWith(std::string text, const std::string& end) {
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return text.size() > end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

std::optional<std::pair<int, int>> parseSize(const std::string& value) {
    const std::size_t x = value.find('x');
    if (x == std::string::npos) return std::nullopt;
    const auto width = base::parseInteger(std::string_view(value).substr(0, x));
    const auto height = base::parseInteger(std::string_view(value).substr(x + 1));
    if (!width || !height || *width < 320 || *width > 16384 || *height < 240 || *height > 16384) return std::nullopt;
    return std::pair{static_cast<int>(*width), static_cast<int>(*height)};
}

/// Takes over one option. The result is empty, or says what was expected.
std::string apply(Options& options, const std::string& name, const std::string& value) {
    const auto whole = [&](long long low, long long high) {
        const auto number = base::parseInteger(value);
        return number && *number >= low && *number <= high ? number : std::nullopt;
    };
    if (name == "--side") {
        if (value == "white") options.side = play::Side::White;
        else if (value == "black") options.side = play::Side::Black;
        else if (value == "random") options.side = play::Side::Random;
        else if (value == "ask" && options.command.empty()) options.side = play::Side::Ask;
        else return options.command.empty() ? "expected white, black, random or ask" : "expected white, black or random";
        options.sideGiven = true;
    } else if (name == "--two-players") {
        options.twoPlayers = true;
    } else if (name == "--level") {
        const auto number = whole(chess::lowestLevel, chess::highestLevel);
        if (!number) return "expected a whole number from 1 to 10";
        options.level = static_cast<int>(*number);
    } else if (name == "--time") {
        const auto number = base::parseDecimal(value);
        if (!number || *number < 0.05 || *number > 600) return "expected seconds from 0.05 to 600";
        options.seconds = number;
    } else if (name == "--fen") {
        std::string reason;
        options.position = chess::Position::fromFen(value, reason);
        if (!options.position) return reason;
    } else if (name == "--open") {
        if (value.empty()) return "expected the name of a file";
        options.open = value;
    } else if (name == "--seed") {
        const auto number = whole(0, 9000000000000000000LL);
        if (!number) return "expected a whole number that is not negative";
        options.seed = static_cast<unsigned long long>(*number);
    } else if (name == "--size") {
        options.size = parseSize(value);
        if (!options.size) return "expected WIDTHxHEIGHT from 320x240 to 16384x16384";
    } else if (name == "--fullscreen") {
        options.fullscreen = true;
    } else if (name == "--quality") {
        if (value == "low") options.quality = Picture::Low;
        else if (value == "normal") options.quality = Picture::Normal;
        else if (value == "high") options.quality = Picture::High;
        else return "expected low, normal or high";
    } else if (name == "--no-animation") {
        options.animate = false;
    } else if (name == "--screenshot") {
        if (!endsWith(value, ".png") && !endsWith(value, ".ppm")) return "expected the name of a file that ends with .png or .ppm";
        options.mode = Mode::Screenshot;
        options.screenshot = value;
        options.screenshotPng = endsWith(value, ".png");
    } else if (name == "--verbose") {
        options.verbose = true;
    } else if (name == "--depth") {
        const auto number = whole(1, chess::Limits::maximumDepth);
        if (!number) return "expected a whole number from 1 to 64";
        options.depth = static_cast<int>(*number);
    } else if (name == "--divide") {
        options.divide = true;
    }
    return "";
}

}  // namespace

bool parseOptions(const std::vector<std::string>& arguments, Options& options, std::string& error) {
    const auto wrong = [&error](std::string text) {
        error = std::move(text);
        return false;
    };
    // Help and version work whatever else is written.
    for (const std::string& argument : arguments) {
        if (argument == "--help") options.mode = Mode::Help;
        else if (argument == "--version") options.mode = Mode::Version;
        else continue;
        return true;
    }
    std::vector<std::string> plain;
    std::vector<std::string> seen;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--headless") {
            if (i != 0) return wrong("--headless has to be the first argument");
            options.mode = Mode::Headless;
            if (++i >= arguments.size()) return wrong("--headless: a command is missing, see --help");
            options.command = arguments[i];
            if (std::none_of(std::begin(commands), std::end(commands), [&](const Command& c) { return options.command == c.name; }))
                return wrong("--headless: unknown command " + shown(options.command) + ", expected perft, moves, bestmove, play, check, selftest or icon");
            continue;
        }
        if (argument.size() < 2 || argument[0] != '-' || (argument[1] >= '0' && argument[1] <= '9')) {
            plain.push_back(argument);
            continue;
        }
        const std::size_t equals = argument.find('=');
        const std::string name = argument.substr(0, equals);
        const auto rule = std::find_if(std::begin(rules), std::end(rules), [&](const Rule& r) { return name == r.name; });
        if (rule == std::end(rules)) return wrong("unknown option " + shown(argument) + ", see --help");
        if (options.command.empty() && !rule->window) return wrong("option " + name + " belongs to a --headless command, see --help");
        if (!options.command.empty() && !contains(rule->commands, options.command))
            return wrong("option " + name + " cannot be used with --headless " + options.command);
        if (std::find(seen.begin(), seen.end(), name) != seen.end()) return wrong("option " + name + " is given twice");
        seen.push_back(name);
        std::string value;
        if (rule->takesValue) {
            if (equals != std::string::npos) {
                value = argument.substr(equals + 1);
            } else {
                if (i + 1 >= arguments.size()) return wrong("option " + name + ": the value is missing");
                value = arguments[++i];
            }
        } else if (equals != std::string::npos) {
            return wrong("option " + name + " has no value, but " + shown(argument.substr(equals + 1)) + " was given");
        }
        const std::string problem = apply(options, name, value);
        if (!problem.empty()) return wrong("option " + name + ": " + shown(value) + ": " + problem);
    }

    const auto command = std::find_if(std::begin(commands), std::end(commands), [&](const Command& c) { return options.command == c.name; });
    const bool wantsArgument = command != std::end(commands) && *command->argument;
    if (wantsArgument && plain.empty()) return wrong("--headless " + options.command + ": expected " + command->argument);
    if (plain.size() > (wantsArgument ? 1U : 0U)) return wrong("unexpected argument " + shown(plain[wantsArgument ? 1 : 0]));
    if (wantsArgument) options.argument = plain[0];
    if (options.command == "perft") {
        const auto depth = base::parseInteger(options.argument);
        if (!depth || *depth < 0 || *depth > 20) return wrong("--headless perft: " + shown(options.argument) + ": expected a depth from 0 to 20");
        options.depth = static_cast<int>(*depth);
    }
    if (options.position && options.open) return wrong("options --fen and --open cannot be used together");
    if (options.twoPlayers && options.sideGiven) return wrong("options --two-players and --side cannot be used together");
    return true;
}

std::string versionText() { return "chess-3d " CHESS3D_VERSION "\n"; }

std::string helpText() {
    return R"(chess-3d - chess against the computer on a three-dimensional board

Usage:
  chess-3d [options]                  open the window
  chess-3d --headless COMMAND ...     work without a display

Options for the window:
  --side white|black|random|ask       side of the player; ask: the first click decides (default)
  --two-players                       two people play at the same computer
  --level N                           strength of the computer from 1 to 10 (default 5, or the last one used)
  --time SECONDS                      upper limit for one computer move, 0.05 to 600
  --fen TEXT                          start from this position
  --open FILE                         continue the last game of a PGN file
  --seed N                            fix all random choices
  --size WxH                          size of the window or picture, 320x240 to 16384x16384
  --fullscreen                        begin in full screen
  --quality low|normal|high           smooth edges, shadows and surfaces (default normal)
  --no-animation                      pieces and view jump
  --screenshot FILE                   write one picture of the position to a .png or .ppm file and end
  --verbose                           report what happens on standard error
  --help, --version                   this text, the version

Commands without a display:
  perft DEPTH [--fen TEXT] [--divide] count the sequences of moves, depth 0 to 20
  moves [--fen TEXT]                  list all legal moves
  bestmove [--fen TEXT] [--level N] [--time S] [--depth N] [--seed N]
                                      let the computer choose a move
  play [--fen TEXT] [--side white|black|random] [--level N] [--time S] [--depth N] [--seed N]
                                      play in the terminal
  check FILE                          replay all games of a PGN file
  selftest                            test the program itself
  icon FILE                           write the icon of the program as an SVG picture

Press H in the window for a list of all keys.
Exit status: 0 success, 1 something could not be done, 2 wrong use.
)";
}

}  // namespace app
