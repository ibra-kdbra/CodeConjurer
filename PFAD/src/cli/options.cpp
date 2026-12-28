#include "cli/options.h"

#include <charconv>
#include <functional>
#include <limits>

namespace calltrace {

namespace {

struct Description {
    char letter;  // 0 if there is only the long form
    const char* name;
    const char* argument;  // nullptr if there is none
    const char* help;
    std::function<void(Options&, const std::string&)> apply;
};

template <typename Number>
Number numberFrom(const std::string& text, const std::string& option, Number least,
                  Number most = std::numeric_limits<Number>::max()) {
    Number number{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error == std::errc::invalid_argument || end != text.data() + text.size() || text.empty())
        throw UsageError(option + ": '" + text + "' is not a whole number");
    if (error == std::errc::result_out_of_range || number < least || number > most)
        throw UsageError(option + ": " + text + " is not between " + std::to_string(least) + " and " +
                         std::to_string(most));
    return number;
}

// Large enough for every purpose, small enough that a line fits into the memory.
constexpr std::uint64_t mostElements = 1'000'000;
constexpr std::uint64_t mostCharacters = 100'000'000;
constexpr int deepestNesting = 100;

void addPointerElements(Options& options, const std::string& text) {
    const std::size_t sign = text.find('=');
    if (sign == std::string::npos || sign == 0 || sign + 1 == text.size())
        throw UsageError("--pointer-elements: '" + text + "' does not have the form NAME=N");
    const std::string name = text.substr(0, sign);
    const std::string count = text.substr(sign + 1);
    auto& target = options.inspection.pointerElements[name];
    if (count.find_first_not_of("0123456789") == std::string::npos) {
        target = numberFrom<std::uint64_t>(count, "--pointer-elements", 0, mostElements);
    } else if (std::string("0123456789+-. ").find(count[0]) != std::string::npos) {
        throw UsageError("--pointer-elements: '" + count + "' is neither a number nor the name of a parameter");
    } else {
        target = count;
    }
}

const std::vector<Description>& descriptions() {
    static const std::vector<Description> all = {
        {'o', "output", "FILE", "write the report to FILE instead of standard error",
         [](Options& o, const std::string& v) {
             if (v.empty()) throw UsageError("--output needs the name of a file");
             o.outputFile = v;
         }},
        {0, "json", nullptr, "write one JSON object per line", [](Options& o, const std::string&) { o.json = true; }},
        {'f', "function", "PATTERN", "only functions whose full name matches; may be repeated",
         [](Options& o, const std::string& v) { o.functions.push_back(v); }},
        {'x', "exclude", "PATTERN", "leave out functions, also those chosen with -f",
         [](Options& o, const std::string& v) { o.excludedFunctions.push_back(v); }},
        {0, "file", "PATTERN", "only functions from matching source files",
         [](Options& o, const std::string& v) { o.files.push_back(v); }},
        {0, "exclude-file", "PATTERN", "leave out functions from matching source files",
         [](Options& o, const std::string& v) { o.excludedFiles.push_back(v); }},
        {'l', "list", nullptr, "list the functions that would be traced and do not start the program",
         [](Options& o, const std::string&) {
             if (o.action == Options::Action::Trace) o.action = Options::Action::List;
         }},
        {'r', "return", nullptr, "report the end of each call with the returned value, too",
         [](Options& o, const std::string&) { o.trace.returns = true; }},
        {'c', "count", nullptr, "no single calls, but a table with the number of calls at the end",
         [](Options& o, const std::string&) { o.count = true; }},
        {0, "time", nullptr, "with -c: also the time from the start to the end of the calls",
         [](Options& o, const std::string&) { o.trace.time = true; }},
        {'d', "depth", "N", "only calls down to this depth; the outermost call has depth 0",
         [](Options& o, const std::string& v) {
             o.trace.deepest = numberFrom<int>(v, "--depth", 0, std::numeric_limits<int>::max());
         }},
        {0, "max-calls", "N", "stop tracing after N calls; the program runs on",
         [](Options& o, const std::string& v) { o.trace.mostCalls = numberFrom<std::uint64_t>(v, "--max-calls", 1); }},
        {0, "elements", "N", "highest number of array elements to show (default 8)",
         [](Options& o, const std::string& v) {
             o.inspection.limits.elements =
                 static_cast<std::size_t>(numberFrom<std::uint64_t>(v, "--elements", 0, mostElements));
         }},
        {0, "string", "N", "highest number of characters of a text to show (default 80)",
         [](Options& o, const std::string& v) {
             o.inspection.limits.characters =
                 static_cast<std::size_t>(numberFrom<std::uint64_t>(v, "--string", 0, mostCharacters));
         }},
        {0, "nesting", "N", "how many levels of members and pointers to follow (default 2)",
         [](Options& o, const std::string& v) {
             o.inspection.limits.nesting = numberFrom<int>(v, "--nesting", 0, deepestNesting);
         }},
        {0, "pointer-elements", "NAME=N",
         "show N elements behind the pointer parameter NAME; N can be the name of the parameter with the length",
         addPointerElements},
        {'p', "pid", "PID", "trace a running program until it ends or Ctrl-C is pressed",
         [](Options& o, const std::string& v) {
             o.process = numberFrom<pid_t>(v, "--pid", 1, std::numeric_limits<pid_t>::max());
         }},
        {0, "no-follow", nullptr, "do not trace child processes",
         [](Options& o, const std::string&) { o.trace.followChildren = false; }},
        {0, "libraries", nullptr, "also functions of shared libraries that have debug information",
         [](Options& o, const std::string&) { o.trace.libraries = true; }},
        {0, "aslr", nullptr, "do not switch off the random arrangement of addresses",
         [](Options& o, const std::string&) { o.trace.keepRandomAddresses = true; }},
        {0, "debug-directory", "DIR", "where separate debug files are installed (default /usr/lib/debug)",
         [](Options& o, const std::string& v) { o.trace.debugDirectory = v; }},
        {0, "addresses", nullptr, "show the address of each called function",
         [](Options& o, const std::string&) { o.addresses = true; }},
        {0, "no-types", nullptr, "leave out the types of the parameters",
         [](Options& o, const std::string&) { o.types = false; }},
        {0, "color", "WHEN", "colored text: auto, always or never (default auto)",
         [](Options& o, const std::string& v) {
             if (v == "auto") {
                 o.color = Options::Color::Auto;
             } else if (v == "always") {
                 o.color = Options::Color::Always;
             } else if (v == "never") {
                 o.color = Options::Color::Never;
             } else {
                 throw UsageError("--color: '" + v + "' is not one of auto, always, never");
             }
         }},
        {'h', "help", nullptr, "show this text",
         [](Options& o, const std::string&) { o.action = Options::Action::Help; }},
        {0, "version", nullptr, "show the version",
         [](Options& o, const std::string&) {
             o.action = Options::Action::Version;
         }},
    };
    return all;
}

const Description& descriptionOf(const std::string& name) {
    for (const Description& description : descriptions())
        if (description.name == name) return description;
    throw UsageError("unknown option '--" + name + "'");
}

const Description& descriptionOfLetter(char letter) {
    for (const Description& description : descriptions())
        if (description.letter == letter && letter != 0) return description;
    throw UsageError(std::string("unknown option '-") + letter + "'");
}

void check(const Options& options) {
    if (options.action == Options::Action::Help || options.action == Options::Action::Version) return;
    if (options.count && options.trace.returns) throw UsageError("--count and --return exclude each other");
    if (options.trace.time && !options.count) throw UsageError("--time only works together with --count");
    if (options.process) {
        if (options.action == Options::Action::List) throw UsageError("--list needs a program, not --pid");
        if (!options.program.empty()) throw UsageError("--pid and a program exclude each other");
        return;
    }
    if (options.program.empty()) throw UsageError("the name of the program is missing");
}

}  // namespace

Options parseOptions(const std::vector<std::string>& arguments) {
    Options options;
    std::size_t next = 0;
    const auto argumentOf = [&](const std::string& option) -> const std::string& {
        if (next >= arguments.size()) throw UsageError(option + " needs an argument");
        return arguments[next++];
    };
    while (next < arguments.size()) {
        // What follows does not matter any more.
        if (options.action == Options::Action::Help || options.action == Options::Action::Version) return options;
        const std::string& word = arguments[next];
        if (word.size() < 2 || word[0] != '-') break;
        ++next;
        if (word == "--") break;
        if (word[1] == '-') {
            const std::size_t sign = word.find('=');
            const bool hasValue = sign != std::string::npos;
            const std::string name = word.substr(2, hasValue ? sign - 2 : sign);
            const Description& description = descriptionOf(name);
            const std::string option = std::string("--") + description.name;
            if (!description.argument && hasValue) throw UsageError(option + " takes no argument");
            if (!description.argument) {
                description.apply(options, {});
            } else {
                description.apply(options, hasValue ? word.substr(sign + 1) : argumentOf(option));
            }
            continue;
        }
        for (std::size_t i = 1; i < word.size(); ++i) {
            const Description& description = descriptionOfLetter(word[i]);
            if (!description.argument) {
                description.apply(options, {});
                continue;
            }
            description.apply(options, i + 1 < word.size() ? word.substr(i + 1) : argumentOf(std::string("-") + word[i]));
            break;
        }
    }
    if (next < arguments.size()) {
        options.program = arguments[next];
        if (options.program.empty()) throw UsageError("the name of the program is empty");
        options.arguments.assign(arguments.begin() + static_cast<std::ptrdiff_t>(next) + 1, arguments.end());
    }
    check(options);
    return options;
}

std::string helpText() {
    std::string text =
        "Usage: calltrace [OPTIONS] [--] PROGRAM [ARGUMENTS...]\n"
        "       calltrace [OPTIONS] -p PID\n"
        "\n"
        "Starts a program and reports every call of its functions with the values of the arguments.\n"
        "The program must have been compiled with debug information (-g).\n"
        "\n"
        "Options:\n";
    constexpr std::size_t column = 34;
    constexpr std::size_t width = 100;
    for (const Description& description : descriptions()) {
        std::string line = description.letter ? std::string("  -") + description.letter + ", " : "      ";
        line += std::string("--") + description.name;
        if (description.argument) line += std::string(" ") + description.argument;
        line.append(line.size() + 2 <= column ? column - line.size() : 2, ' ');
        const std::string help = description.help;
        std::size_t start = 0;
        while (help.size() - start > width - column) {
            const std::size_t space = help.rfind(' ', start + width - column);
            line += help.substr(start, space - start) + "\n" + std::string(column, ' ');
            start = space + 1;
        }
        text += line + help.substr(start) + "\n";
    }
    text +=
        "\n"
        "In a pattern * stands for any text and ? for one character; it must match the whole name.\n"
        "\n"
        "Exit status: that of the program; 128+N if signal N has ended it; 125 if calltrace itself failed;\n"
        "126 if the program cannot be executed; 127 if it was not found.\n";
    return text;
}

}  // namespace calltrace
