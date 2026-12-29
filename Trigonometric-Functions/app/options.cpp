#include "options.hpp"

#include <algorithm>
#include <cmath>

#include "trig/text.hpp"

namespace app {

using namespace trig;

namespace {

constexpr int smallestSize = 64;
constexpr int largestSize = 16384;
constexpr double longestTime = 1e9;

struct Limits {
    Amount low;
    Amount high;
};

/// Long values are shortened in messages, but not in the middle of a character.
std::string shown(const std::string& value) {
    constexpr std::size_t longest = 60;
    if (value.size() <= longest) return "'" + printable(value) + "'";
    std::size_t end = longest;
    while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80) --end;
    return "'" + printable(value.substr(0, end)) + "...'";
}

std::string wrong(const std::string& option, const std::string& value, const std::string& allowed) {
    return "option " + option + ": " + shown(value) + ": " + allowed;
}

/// Reads MIN:MAX.
std::optional<Limits> parseLimits(const std::string& option, const std::string& value, Unit unit, std::string& error) {
    const std::string form = unit == Unit::Degrees ? "expected MIN:MAX in decimal numbers, for example -360:360"
                                                   : "expected MIN:MAX, for example -1.5:1.5 or -2pi:pi/2";
    const std::size_t colon = value.find(':');
    if (colon == std::string::npos || value.find(':', colon + 1) != std::string::npos) {
        error = wrong(option, value, form);
        return std::nullopt;
    }
    const std::string parts[2] = {value.substr(0, colon), value.substr(colon + 1)};
    Amount amounts[2];
    for (int i = 0; i < 2; ++i) {
        const auto amount = parseAmount(parts[i], unit == Unit::Radians);
        if (!amount) {
            const bool withPi = unit == Unit::Degrees && parseAmount(parts[i], true);
            error = wrong(option, value, withPi ? "pi cannot be used with --unit degrees" : form);
            return std::nullopt;
        }
        amounts[i] = *amount;
    }
    if (!(amounts[0].plain() < amounts[1].plain())) {
        error = wrong(option, value, "MIN must be smaller than MAX");
        return std::nullopt;
    }
    return Limits{amounts[0], amounts[1]};
}

bool writtenWithoutPi(const Limits& limits) { return !limits.low.ofPi && !limits.high.ofPi; }

/// Turns the limits of an axis into the middle and the size of the visible part.
bool applyLimits(const std::string& option, const std::string& value, const Limits& limits, Meaning meaning, double& middle, double& size, std::string& error) {
    const double low = toPlane(meaning, limits.low.plain());
    const double high = toPlane(meaning, limits.high.plain());
    middle = low + (high - low) / 2;
    size = high - low;
    // Far from the origin the limits themselves are rounded, and so is their difference.
    const double rounding = 1e-15 * (std::abs(low) + std::abs(high));
    if (size < smallestWidth && size >= smallestWidth * (1 - 1e-9) - rounding) size = smallestWidth;
    if (size > largestWidth && size <= largestWidth * (1 + 1e-9)) size = largestWidth;
    if (!(size >= smallestWidth && size <= largestWidth)) {
        error = wrong(option, value,
                      "the visible part must be between " + formatNumber(fromPlane(meaning, smallestWidth), 6) + " and " +
                          formatNumber(fromPlane(meaning, largestWidth), 6) + " wide");
        return false;
    }
    if (!(std::abs(middle) <= farthestMiddle)) {
        error = wrong(option, value, "the middle must be between -" + formatNumber(fromPlane(meaning, farthestMiddle), 6) + " and " +
                                         formatNumber(fromPlane(meaning, farthestMiddle), 6));
        return false;
    }
    return true;
}

std::optional<std::vector<Function>> parseFunctions(const std::string& value) {
    if (value == "none") return std::vector<Function>{};
    if (value == "all") return std::vector<Function>(allFunctions.begin(), allFunctions.end());
    std::vector<Function> functions;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = std::min(value.find(',', start), value.size());
        const auto f = functionNamed(std::string_view(value).substr(start, end - start));
        if (!f) return std::nullopt;
        if (std::find(functions.begin(), functions.end(), *f) == functions.end()) functions.push_back(*f);
        if (end == value.size()) return functions;
        start = end + 1;
    }
}

std::string endingOf(const std::string& file) {
    const std::size_t dot = file.find_last_of("./\\");
    return dot == std::string::npos || file[dot] != '.' ? "" : file.substr(dot + 1);
}

/// The texts of all options as they were given; they are read when all are known, because the unit changes the meaning of the others.
struct Given {
    std::optional<std::string> render, functions, x, y, unit, size, theme, animation, time, step, format;
    bool table = false;
};

}  // namespace

std::optional<Options> parseOptions(const std::vector<std::string>& arguments, std::string& error) {
    Given given;
    struct WithValue {
        const char* name;
        std::optional<std::string>* text;
    };
    const WithValue withValue[] = {
        {"--render", &given.render}, {"--functions", &given.functions}, {"--x", &given.x},         {"--y", &given.y},
        {"--unit", &given.unit},     {"--size", &given.size},           {"--theme", &given.theme}, {"--animation", &given.animation},
        {"--time", &given.time},     {"--step", &given.step},           {"--format", &given.format},
    };
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--") {
            if (i + 1 < arguments.size()) {
                error = "unexpected argument " + shown(arguments[i + 1]) + "; the name of a picture file goes after --render";
                return std::nullopt;
            }
            break;
        }
        if (argument.size() < 2 || argument[0] != '-') {
            error = "unexpected argument " + shown(argument) + "; the name of a picture file goes after --render";
            return std::nullopt;
        }
        const std::size_t equals = argument.find('=');
        const std::string name = argument.substr(0, equals);
        const auto known = std::find_if(std::begin(withValue), std::end(withValue), [&](const WithValue& option) { return name == option.name; });
        if (known != std::end(withValue)) {
            if (equals != std::string::npos) {
                *known->text = argument.substr(equals + 1);
            } else if (i + 1 < arguments.size() && arguments[i + 1].substr(0, 2) != "--") {
                *known->text = arguments[++i];
            } else {
                error = "option " + name + " needs a value";
                return std::nullopt;
            }
            if ((*known->text)->empty()) {
                error = "option " + name + ": '': the value must not be empty";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--table" || name == "--help" || name == "--version" || name == "-h") {
            if (equals != std::string::npos) {
                error = "option " + name + " takes no value, but got " + shown(argument.substr(equals + 1));
                return std::nullopt;
            }
            if (name == "--table") {
                given.table = true;
                continue;
            }
            options.task = name == "--version" ? Options::Task::Version : Options::Task::Help;
            return options;
        }
        error = "unknown option " + shown(name) + "; --help lists all options";
        return std::nullopt;
    }

    if (given.render && given.table) {
        error = "options --render and --table cannot be used together";
        return std::nullopt;
    }
    options.task = given.render ? Options::Task::Render : given.table ? Options::Task::Table : Options::Task::Window;
    Settings& settings = options.settings;

    if (given.unit) {
        if (*given.unit != "radians" && *given.unit != "degrees") {
            error = wrong("--unit", *given.unit, "expected radians or degrees");
            return std::nullopt;
        }
        settings.unit = *given.unit == "degrees" ? Unit::Degrees : Unit::Radians;
    }
    options.columns = {Function::Sin};
    if (given.functions) {
        const auto functions = parseFunctions(*given.functions);
        if (!functions) {
            error = wrong("--functions", *given.functions, "expected names separated by commas: sin cos tan asin acos atan, or all, or none");
            return std::nullopt;
        }
        options.columns = *functions;
    }
    settings.functions = FunctionSet(options.columns);
    if (given.theme) {
        if (*given.theme != "dark" && *given.theme != "light") {
            error = wrong("--theme", *given.theme, "expected dark or light");
            return std::nullopt;
        }
        settings.theme = *given.theme == "light" ? Theme::Light : Theme::Dark;
    }
    if (given.animation) {
        if (*given.animation == "trace") {
            settings.animation = Animation::Trace;
        } else if (*given.animation == "circle") {
            settings.animation = Animation::Circle;
        } else if (*given.animation != "none") {
            error = wrong("--animation", *given.animation, "expected none, trace or circle");
            return std::nullopt;
        }
    }
    if (given.time) {
        const auto time = parseDecimal(*given.time);
        if (!time || *time < 0 || *time > longestTime) {
            error = wrong("--time", *given.time, "expected a number of seconds from 0 to " + formatNumber(longestTime));
            return std::nullopt;
        }
        options.time = *time;
    }
    if (given.size) {
        const std::size_t cross = given.size->find('x');
        const auto width = cross == std::string::npos ? std::nullopt : parseCount(std::string_view(*given.size).substr(0, cross));
        const auto height = cross == std::string::npos ? std::nullopt : parseCount(std::string_view(*given.size).substr(cross + 1));
        const auto good = [](std::optional<int> n) { return n && *n >= smallestSize && *n <= largestSize; };
        if (!good(width) || !good(height)) {
            error = wrong("--size", *given.size, "expected WIDTHxHEIGHT from 64x64 to 16384x16384");
            return std::nullopt;
        }
        options.width = width;
        options.height = height;
    }

    std::optional<Limits> limitsX, limitsY;
    if (given.x && !(limitsX = parseLimits("--x", *given.x, settings.unit, error))) return std::nullopt;
    if (given.y && !(limitsY = parseLimits("--y", *given.y, settings.unit, error))) return std::nullopt;
    settings.decimalX = limitsX && writtenWithoutPi(*limitsX);
    settings.decimalY = limitsY && writtenWithoutPi(*limitsY);

    if (options.task == Options::Task::Table) {
        if (given.format) {
            if (*given.format != "text" && *given.format != "csv") {
                error = wrong("--format", *given.format, "expected text or csv for a table");
                return std::nullopt;
            }
            options.tableFormat = *given.format == "csv" ? TableFormat::Csv : TableFormat::Text;
        }
        const Meaning meaning = meaningOfX(settings);
        const bool degrees = meaning == Meaning::Degrees;
        const Limits limits = limitsX.value_or(degrees ? Limits{{-360}, {360}} : Limits{{-2, true}, {2, true}});
        Amount step = usualStep(meaning, toPlane(meaning, limits.low.plain()), toPlane(meaning, limits.high.plain()));
        if (given.step) {
            const auto wanted = parseAmount(*given.step, settings.unit == Unit::Radians);
            if (!wanted || !(wanted->plain() > 0)) {
                error = wrong("--step", *given.step,
                              settings.unit == Unit::Radians ? "expected a number larger than 0, for example 0.1 or pi/12"
                                                             : "expected a decimal number larger than 0, for example 15");
                return std::nullopt;
            }
            step = *wanted;
        }
        std::string problem;
        options.steps = limitsX ? Steps::make(limits.low, limits.high, step, problem) : Steps::multiples(limits.low, limits.high, step, problem);
        if (!options.steps) {
            error = given.step ? wrong("--step", *given.step, problem) : wrong("--x", *given.x, problem);
            return std::nullopt;
        }
        return options;
    }

    if (given.step) {
        error = "option --step: " + shown(*given.step) + ": it can only be used with --table";
        return std::nullopt;
    }
    if (limitsX && !applyLimits("--x", *given.x, *limitsX, meaningOfX(settings), settings.view.x, settings.view.width, error)) return std::nullopt;
    if (limitsY) {
        double height = 1;
        if (!applyLimits("--y", *given.y, *limitsY, meaningOfY(settings), settings.view.y, height, error)) return std::nullopt;
        settings.view.height = height;
    }

    if (options.task == Options::Task::Render) {
        options.file = *given.render;
        const std::string name = given.format ? *given.format : options.file == "-" ? "" : endingOf(options.file);
        const auto format = formatNamed(name);
        if (!format) {
            error = given.format          ? wrong("--format", *given.format, "expected png, svg or ppm for a picture")
                    : options.file == "-" ? wrong("--render", "-", "the standard output needs --format png, svg or ppm")
                                          : wrong("--render", options.file, "the name must end with .png, .svg or .ppm, or --format must be given");
            return std::nullopt;
        }
        options.pictureFormat = *format;
    } else if (given.format) {
        error = "option --format: " + shown(*given.format) + ": it can only be used with --render or --table";
        return std::nullopt;
    }
    return options;
}

std::string printable(std::string text) {
    for (char& c : text)
        if (static_cast<unsigned char>(c) < 32 || c == 127) c = '?';
    return text;
}

std::string helpText() {
    return R"(TrigonometricFunctions - graphs and values of sine, cosine, tangent and their inverse functions

Usage:
  TrigonometricFunctions [OPTIONS]                 open the window
  TrigonometricFunctions --render FILE [OPTIONS]   write one picture; needs no display
  TrigonometricFunctions --table [OPTIONS]         write a table of values; needs no display

Options:
  --functions LIST     sin cos tan asin acos atan, separated by commas; all; none (default sin)
  --x MIN:MAX          visible part, or range of the table (default -2pi:2pi)
  --y MIN:MAX          visible part (default: both axes have the same scale)
  --unit NAME          radians or degrees (default radians)
  --size WxH           size of window or picture, 64x64 to 16384x16384 (default 1280x720)
  --theme NAME         dark or light (default dark)
  --animation NAME     none, trace or circle (default none)
  --time SECONDS       moment of the animation, 0 to 1000000000 (default 0)
  --step N             distance of two rows of the table (default: a tenth of a large mark)
  --format NAME        png, svg or ppm for a picture (default: from the end of the file name),
                       text or csv for a table (default text)
  --help, --version    this text, the version

Numbers are decimal, or contain pi: -1.5, 2pi, pi/2, 3pi/4. With --unit degrees angles are decimal degrees.
FILE can be - for the standard output. An option can also be written as --name=VALUE.
Press H in the window for a list of all keys.
Exit status: 0 success, 1 something could not be done, 2 wrong use.
)";
}

}  // namespace app
