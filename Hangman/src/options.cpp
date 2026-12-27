#include "options.h"

#include "unicode.h"

#include <functional>
#include <limits>

namespace hangman {
namespace {

struct BadOption {
    std::string message;
};

std::uint64_t wholeNumber(const std::string& name, const std::string& text, std::uint64_t low, std::uint64_t high) {
    bool isValid = !text.empty();
    std::uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            isValid = false;
            break;
        }
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            isValid = false;
            break;
        }
        value = value * 10 + digit;
    }
    if (!isValid || value < low || value > high) {
        throw BadOption{name + " needs a whole number from " + std::to_string(low) + " to " + std::to_string(high) +
                        ", not \"" + printable(text) + "\""};
    }
    return value;
}

// Digits with at most one point. The functions of the library would also take "nan", "1e9" and a comma.
double seconds(const std::string& name, const std::string& text) {
    double value = 0;
    double place = 0;
    bool isValid = text.size() <= 12;
    int digits = 0;
    for (char c : text) {
        if (c == '.' && place == 0) {
            place = 1;
        } else if (c >= '0' && c <= '9') {
            ++digits;
            if (place == 0) {
                value = value * 10 + (c - '0');
            } else {
                place /= 10;
                value += (c - '0') * place;
            }
        } else {
            isValid = false;
        }
    }
    if (!isValid || digits == 0 || value < 0.5 || value > 3600) {
        throw BadOption{name + " needs a number of seconds from 0.5 to 3600, not \"" + printable(text) + "\""};
    }
    return value;
}

struct OptionKind {
    const char* name;
    bool hasValue;
    std::function<void(Options&, const std::string& name, const std::string& value)> apply;
};

void choose(Options& options, Task task) {
    if (options.task != Task::Play && options.task != task) {
        throw BadOption{"--check and --list-info cannot be used together"};
    }
    options.task = task;
}

const std::vector<OptionKind>& kinds() {
    using O = Options;
    using S = const std::string&;
    static const std::vector<OptionKind> all = {
        {"--words", true, [](O& o, S, S value) { o.wordsPath = value; }},
        {"--check", true,
         [](O& o, S, S value) {
             choose(o, Task::Check);
             o.checkPath = value;
         }},
        {"--list-info", false, [](O& o, S, S) { choose(o, Task::ListInfo); }},
        {"--category", true, [](O& o, S, S value) { o.category = value; }},
        {"--errors", true, [](O& o, S n, S value) { o.maxErrors = static_cast<int>(wholeNumber(n, value, 1, 26)); }},
        {"--no-hint", false, [](O& o, S, S) { o.hideHint = true; }},
        {"--min-length", true,
         [](O& o, S n, S value) { o.minLength = static_cast<int>(wholeNumber(n, value, 1, 40)); }},
        {"--max-length", true,
         [](O& o, S n, S value) { o.maxLength = static_cast<int>(wholeNumber(n, value, 1, 40)); }},
        {"--seed", true,
         [](O& o, S n, S value) {
             o.seed = wholeNumber(n, value, 0, std::numeric_limits<std::uint64_t>::max());
         }},
        {"--auto-next", true, [](O& o, S n, S value) { o.autoNextSeconds = seconds(n, value); }},
        {"--mute", false, [](O& o, S, S) { o.mute = true; }},
        {"--no-save", false, [](O& o, S, S) { o.save = false; }},
        {"--no-repeat", false, [](O& o, S, S) { o.repeatLostWords = false; }},
        {"--strict-accents", false, [](O& o, S, S) { o.strictAccents = true; }},
        {"--terminal", false, [](O& o, S, S) { o.terminal = true; }},
        {"--help", false, [](O& o, S, S) { o.task = Task::Help; }},
        {"--version", false, [](O& o, S, S) { o.task = Task::Version; }},
    };
    return all;
}

void apply(Options& options, const std::vector<std::string>& arguments) {
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        const std::size_t equals = argument.find('=');
        const std::string name = argument.substr(0, equals);
        const OptionKind* kind = nullptr;
        for (const OptionKind& candidate : kinds()) {
            if (name == candidate.name) {
                kind = &candidate;
            }
        }
        if (kind == nullptr) {
            throw BadOption{"unknown argument \"" + printable(argument) + "\""};
        }
        std::string value;
        if (equals != std::string::npos) {
            if (!kind->hasValue) {
                throw BadOption{name + " takes no value"};
            }
            value = argument.substr(equals + 1);
        } else if (kind->hasValue) {
            if (i + 1 == arguments.size()) {
                throw BadOption{name + " needs a value"};
            }
            value = arguments[++i];
        }
        if (kind->hasValue && value.empty()) {
            throw BadOption{name + " needs a value"};
        }
        kind->apply(options, name, value);
        if (options.task == Task::Help || options.task == Task::Version) {
            return;
        }
    }
    if (options.minLength > options.maxLength) {
        throw BadOption{"--min-length must not be larger than --max-length"};
    }
    if (options.task == Task::Play && options.terminal && options.wordsPath == "-") {
        throw BadOption{"--words - cannot be used with --terminal, which reads the guesses from standard input"};
    }
}

} // namespace

ParsedOptions parseOptions(const std::vector<std::string>& arguments) {
    ParsedOptions parsed;
    try {
        apply(parsed.options, arguments);
    } catch (const BadOption& bad) {
        parsed.error = bad.message;
    }
    return parsed;
}

std::string helpText() {
    return "Usage: hangman [options]\n"
           "\n"
           "Guess the word letter by letter before the drawing of the gallows is complete.\n"
           "\n"
           "Words\n"
           "  --words FILE         play with this list, - reads standard input\n"
           "  --check FILE         check a list and stop\n"
           "  --list-info          describe the list that would be used and stop\n"
           "  --category NAME      only words of this category\n"
           "  --min-length N       only words with at least N letters (1 to 40)\n"
           "  --max-length N       only words with at most N letters (1 to 40)\n"
           "Rules\n"
           "  --errors N           allowed errors, 1 to 26 (default 6)\n"
           "  --no-hint            hide the hint; showing it costs one error\n"
           "  --strict-accents     letters with accents have to be typed exactly\n"
           "  --seed N             the same guesses meet the same words every time\n"
           "  --no-repeat          do not bring lost words back early\n"
           "Program\n"
           "  --terminal           play with lines of text instead of a window\n"
           "  --auto-next SECONDS  start the next round without a key (0.5 to 3600)\n"
           "  --mute               no sound\n"
           "  --no-save            do not read or write statistics\n"
           "  --help, --version\n"
           "\n"
           "Exit status: 0 normal end, 1 no display or a file cannot be read or written,\n"
           "2 wrong use, 3 errors in the word list (--check) or no usable word.\n";
}

} // namespace hangman
