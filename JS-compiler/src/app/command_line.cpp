#include "app/command_line.h"

#include <algorithm>
#include <limits>

namespace jsteps {

namespace {

struct OptionInfo {
    const char* name;
    const char* value;  // null if it has none
    const char* text;
};

constexpr OptionInfo kOptions[] = {
    {"-e", "TEXT", "use TEXT as the program instead of a file"},
    {"-o", "OUT", "write the result to the file OUT; - is standard output"},
    {"--json", nullptr, "print JSON"},
    {"--binary", nullptr, "write binary bytecode instead of assembly text"},
    {"--trace", nullptr, "report each step to standard error"},
    {"--max-call-depth", "N", "most nested calls (10000)"},
    {"--max-steps", "N", "stop after N steps; 0 means no limit (0)"},
    {"--max-memory", "SIZE", "most memory for the script in bytes, or with K, M or G behind the number (1G)"},
    {"--seed", "N", "start value of Math.random; without it each run is different"},
    {"--rounds", "N", "how often each program runs (5)"},
    {"--node", nullptr, "measure the same programs with node, too"},
};

struct CommandInfo {
    const char* name;
    const char* arguments;
    int least;  // number of files
    int most;
    const char* text;
    const char* options;  // separated by blanks
};

constexpr const char* kLimits = " --trace --max-call-depth --max-steps --seed ";
constexpr int kMany = std::numeric_limits<int>::max();

constexpr CommandInfo kCommands[] = {
    {"run", "FILE", 1, 1, "compile the program and run it in the virtual machine", " -e "},
    {"interpret", "FILE", 1, 1, "run the program by walking through its syntax tree", " -e "},
    {"check", "FILE", 1, 1, "only look for syntax errors", " -e "},
    {"tokens", "FILE", 1, 1, "show the tokens", " -e --json "},
    {"ast", "FILE", 1, 1, "show the syntax tree", " -e --json "},
    {"compile", "FILE", 1, 1, "translate to assembly text or to binary bytecode", " -e -o --binary "},
    {"assemble", "FILE", 1, 1, "translate assembly text to binary bytecode", " -o "},
    {"disasm", "FILE", 1, 1, "translate binary bytecode to assembly text", " -o "},
    {"exec", "FILE", 1, 1, "run assembly text or binary bytecode in the virtual machine", " "},
    {"bench", "[FILE...]", 0, kMany, "compare the speed of both engines", " --rounds --node "},
    {"help", "[COMMAND]", 0, 1, "explain the commands", " "},
};

const CommandInfo* findCommand(const std::string& name) {
    for (const CommandInfo& command : kCommands) {
        if (name == command.name) {
            return &command;
        }
    }
    return nullptr;
}

bool runs(const CommandInfo& command) {
    const std::string name = command.name;
    return name == "run" || name == "interpret" || name == "exec";
}

bool accepts(const CommandInfo& command, const std::string& option) {
    if (option == "--max-memory") {
        return command.least == 1;  // everything that reads a program
    }
    const std::string padded = " " + option + " ";
    return std::string(command.options).find(padded) != std::string::npos ||
           (runs(command) && std::string(kLimits).find(padded) != std::string::npos);
}

std::uint64_t readNumber(const std::string& option, const std::string& text, std::uint64_t most) {
    std::uint64_t value = 0;
    bool valid = !text.empty();
    for (const char c : text) {
        const auto digit = static_cast<unsigned>(c - '0');
        if (c < '0' || c > '9' || value > (most - digit) / 10) {
            valid = false;
            break;
        }
        value = value * 10 + digit;
    }
    if (!valid) {
        throw UsageError("'" + text + "' is no whole number from 0 to " + std::to_string(most) + " for " + option);
    }
    return value;
}

std::size_t readSize(const std::string& option, const std::string& text) {
    unsigned shift = 0;
    if (!text.empty()) {
        const char unit = text.back();
        shift = unit == 'K' || unit == 'k'   ? 10
                : unit == 'M' || unit == 'm' ? 20
                : unit == 'G' || unit == 'g' ? 30
                                             : 0;
    }
    const std::uint64_t most = std::numeric_limits<std::size_t>::max() >> shift;
    return static_cast<std::size_t>(readNumber(option, shift == 0 ? text : text.substr(0, text.size() - 1), most)
                                    << shift);
}

void apply(CommandLine& line, const std::string& name, const std::string& value) {
    constexpr std::uint64_t kMost32 = std::numeric_limits<std::uint32_t>::max();
    constexpr std::uint64_t kMost64 = std::numeric_limits<std::uint64_t>::max();
    if (name == "-e") {
        line.hasText = true;
        line.text = value;
    } else if (name == "-o") {
        if (value.empty()) {
            throw UsageError("-o needs the name of a file", line.command);
        }
        line.out = value;
    } else if (name == "--json") {
        line.json = true;
    } else if (name == "--binary") {
        line.binary = true;
    } else if (name == "--trace") {
        line.run.trace = true;
    } else if (name == "--node") {
        line.node = true;
    } else if (name == "--max-call-depth") {
        line.run.maxCallDepth = static_cast<std::uint32_t>(readNumber(name, value, kMost32));
    } else if (name == "--max-steps") {
        line.run.maxSteps = readNumber(name, value, kMost64);
    } else if (name == "--max-memory") {
        line.run.maxMemory = readSize(name, value);
    } else if (name == "--seed") {
        line.run.seed = readNumber(name, value, kMost64);
        line.run.hasSeed = true;
    } else {
        line.rounds = static_cast<unsigned>(readNumber(name, value, 1000000));
        if (line.rounds == 0) {
            throw UsageError("--rounds needs at least 1");
        }
    }
}

std::string optionLine(const OptionInfo& option) {
    std::string left = std::string("  ") + option.name + (option.value == nullptr ? "" : std::string(" ") + option.value);
    left.resize(std::max<std::size_t>(left.size() + 1, 23), ' ');
    return left + option.text + "\n";
}

}  // namespace

CommandLine parseCommandLine(const std::vector<std::string>& arguments) {
    CommandLine line;
    if (arguments.empty()) {
        throw UsageError("a command or a file is missing");
    }
    std::size_t at = 0;
    if (arguments[0] == "--version" || arguments[0] == "--help" || arguments[0] == "-h") {
        if (arguments.size() > 1) {
            throw UsageError("nothing can follow after " + arguments[0]);
        }
        line.command = arguments[0] == "--version" ? "version" : "help";
        return line;
    }
    const CommandInfo* command = findCommand(arguments[0]);
    const bool isNamed = command != nullptr;
    if (isNamed) {
        ++at;
    } else {
        command = findCommand("run");
    }
    line.command = command->name;

    bool onlyFiles = false;
    for (; at < arguments.size(); ++at) {
        const std::string& argument = arguments[at];
        if (onlyFiles || argument == "-" || argument.empty() || argument[0] != '-') {
            line.files.push_back(argument);
            continue;
        }
        if (argument == "--") {
            onlyFiles = true;
            continue;
        }
        if (argument == "--help" || argument == "-h") {
            line.files.assign(1, line.command);
            line.command = "help";
            return line;
        }
        // --name=value is the same as --name value.
        const std::size_t equals = argument.compare(0, 2, "--") == 0 ? argument.find('=') : std::string::npos;
        const std::string name = argument.substr(0, equals);
        const auto* option =
            std::find_if(std::begin(kOptions), std::end(kOptions), [&](const OptionInfo& item) { return name == item.name; });
        if (option == std::end(kOptions)) {
            throw UsageError("unknown option " + name, line.command);
        }
        if (!accepts(*command, name)) {
            throw UsageError(std::string("the command ") + command->name + " has no option " + name, line.command);
        }
        std::string value;
        if (option->value == nullptr) {
            if (equals != std::string::npos) {
                throw UsageError(name + " takes no value", line.command);
            }
        } else if (equals != std::string::npos) {
            value = argument.substr(equals + 1);
        } else if (at + 1 < arguments.size()) {
            value = arguments[++at];
        } else {
            throw UsageError(name + " needs a value: " + option->value, line.command);
        }
        apply(line, name, value);
    }

    if (!isNamed && !line.files.empty() && (line.hasText || line.files.size() > 1) && findCommand(line.files[0]) != nullptr) {
        throw UsageError("the command " + line.files[0] + " has to stand in front of all options");
    }
    if (line.hasText && !line.files.empty()) {
        throw UsageError("either a file or -e can be given, not both", line.command);
    }
    const auto count = static_cast<long long>(line.files.size()) + (line.hasText ? 1 : 0);
    if (count < command->least) {
        throw UsageError("the name of the file is missing", line.command);
    }
    if (count > command->most && !isNamed) {
        // Most likely a mistyped command.
        throw UsageError("'" + line.files[0] + "' is no command, and only one file can be run");
    }
    if (count > command->most) {
        throw UsageError("too many arguments, '" + line.files[static_cast<std::size_t>(command->most)] + "' is not expected",
                         line.command);
    }
    if (line.command == "assemble" && line.out.empty()) {
        throw UsageError("the option -o with the name of the result is missing", line.command);
    }
    return line;
}

std::string generalHelp() {
    std::string out =
        "Usage: jsteps COMMAND [OPTIONS] FILE\n"
        "       jsteps [OPTIONS] FILE            the same as jsteps run\n\n"
        "Runs programs in a subset of JavaScript and shows the steps on the way.\n\nCommands:\n";
    for (const CommandInfo& command : kCommands) {
        std::string left = std::string("  ") + command.name + " " + command.arguments;
        left.resize(23, ' ');
        out += left + command.text + "\n";
    }
    return out +
           "  --version            show the version\n\n"
           "FILE can be - for standard input. -- ends the options.\n"
           "jsteps help COMMAND lists the options of a command.\n\n"
           "Exit status: 0 success, 1 uncaught exception of the script, 2 wrong use or a\n"
           "file that cannot be read or written, 3 invalid input, 4 a limit was reached.\n";
}

std::string helpFor(const std::string& name) {
    const CommandInfo* command = findCommand(name);
    if (command == nullptr) {
        throw UsageError("there is no command " + name);
    }
    std::string out = std::string("Usage: jsteps ") + command->name + " [OPTIONS] " + command->arguments + "\n\n" +
                      static_cast<char>(command->text[0] - 'a' + 'A') + (command->text + 1) + ".\n";
    std::string options;
    for (const OptionInfo& option : kOptions) {
        options += accepts(*command, option.name) ? optionLine(option) : "";
    }
    return options.empty() ? out : out + "\nOptions:\n" + options;
}

}  // namespace jsteps
