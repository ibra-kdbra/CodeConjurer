#include "command_line.h"

#include <array>

#include "../core/text.h"

namespace abidump {
namespace {

using Command = CommandLine::Command;

/// The commands an option belongs to.
constexpr unsigned for_symbols = 1, for_vtables = 2, for_classes = 4, for_diff = 8, for_all = 15;

struct Option {
    const char* name;
    unsigned commands;
    void (*apply)(CommandLine&);
};

const std::array options = {
    Option{"-i", for_all, [](CommandLine& line) { line.ignore_case = true; }},
    Option{"-F", for_all, [](CommandLine& line) { line.plain_text = true; }},
    Option{"--json", for_all, [](CommandLine& line) { line.json = true; }},
    Option{"--no-demangle", for_all, [](CommandLine& line) { line.no_demangle = true; }},
    Option{"--show-mangled", for_symbols, [](CommandLine& line) { line.symbols.show_mangled = true; }},
    Option{"--dynamic", for_symbols, [](CommandLine& line) { line.symbols.dynamic = true; }},
    Option{"--defined", for_symbols, [](CommandLine& line) { line.symbols.only_defined = true; }},
    Option{"--exported", for_symbols, [](CommandLine& line) { line.symbols.only_exported = true; }},
    Option{"--undefined", for_symbols | for_vtables, [](CommandLine& line) { line.symbols.only_undefined = line.tables.undefined = true; }},
    Option{"--details", for_symbols | for_vtables, [](CommandLine& line) { line.symbols.details = line.tables.details = true; }},
    Option{"--all", for_symbols | for_vtables, [](CommandLine& line) { line.symbols.all = line.tables.all = true; }},
    Option{"--ids", for_vtables, [](CommandLine& line) { line.tables.numbers = true; }},
    Option{"--aliases", for_vtables, [](CommandLine& line) { line.tables.aliases = true; }},
    Option{"--tree", for_classes, [](CommandLine& line) { line.classes.tree = true; }},
    Option{"--breaking", for_diff, [](CommandLine& line) { line.compare.only_breaking = true; }},
};

struct CommandName {
    const char* name;
    Command command;
    unsigned bit;
};

constexpr CommandName commands[] = {{"symbols", Command::symbols, for_symbols},
                                    {"vtables", Command::vtables, for_vtables},
                                    {"classes", Command::classes, for_classes},
                                    {"diff", Command::diff, for_diff}};

std::string quoted(const std::string& argument) { return "'" + printable(argument) + "'"; }

void set_order(CommandLine& line, const std::string& key) {
    if (key == "address") {
        line.symbols.order = SymbolOptions::Order::address;
    } else if (key == "name") {
        line.symbols.order = SymbolOptions::Order::name;
    } else if (key == "size") {
        line.symbols.order = SymbolOptions::Order::size;
    } else {
        throw UsageError("--sort knows address, name and size, but not " + quoted(key));
    }
}

}  // namespace

CommandLine parse_command_line(const std::vector<std::string>& arguments) {
    CommandLine line;
    if (arguments.empty()) throw UsageError("the name of a file is missing");
    if (arguments.size() == 1 && arguments[0] == "help") return line;

    std::vector<std::string> words;
    std::vector<std::string> used;
    bool options_end = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (options_end || argument == "-" || !starts_with(argument, "-")) {
            words.push_back(argument);
            continue;
        }
        if (argument == "--") {
            options_end = true;
            continue;
        }
        if (argument == "--help" || argument == "-h") return CommandLine();
        if (argument == "--version") {
            line.command = Command::version;
            return line;
        }
        used.push_back(argument);
        if (argument == "--sort") {
            if (++i == arguments.size()) throw UsageError("--sort needs a word behind it: address, name or size");
            set_order(line, arguments[i]);
        } else if (starts_with(argument, "--sort=")) {
            set_order(line, argument.substr(7));
            used.back() = "--sort";
        } else {
            const Option* known = nullptr;
            for (const Option& option : options) {
                if (argument == option.name) known = &option;
            }
            if (known == nullptr) throw UsageError("there is no option " + quoted(argument));
            known->apply(line);
        }
    }

    if (words.empty()) throw UsageError("the name of a file is missing");
    line.file = words[0];
    if (words.size() < 2) throw UsageError("the subcommand is missing: symbols, vtables, classes or diff");
    unsigned bit = 0;
    for (const CommandName& command : commands) {
        if (words[1] != command.name) continue;
        line.command = command.command;
        bit = command.bit;
    }
    if (bit == 0) throw UsageError("there is no subcommand " + quoted(words[1]) + "; the subcommands are symbols, vtables, classes and diff");

    for (const std::string& name : used) {
        unsigned allowed = for_symbols;  // --sort
        for (const Option& option : options) {
            if (name == option.name) allowed = option.commands;
        }
        if ((allowed & bit) == 0) throw UsageError("the option " + name + " does not belong to " + words[1]);
    }
    std::size_t next = 2;
    if (line.command == Command::diff) {
        if (words.size() < 3) throw UsageError("diff needs the name of the new file");
        line.new_file = words[next++];
        if (line.file == "-" && line.new_file == "-") throw UsageError("standard input can only be one of the two files");
    }
    if (next < words.size()) line.filter = words[next++];
    if (next < words.size()) throw UsageError("there is one argument too many: " + quoted(words[next]));
    if (line.command == Command::symbols && line.symbols.only_undefined && (line.symbols.only_defined || line.symbols.only_exported)) {
        throw UsageError("--undefined cannot be used together with --defined or --exported");
    }
    return line;
}

const char* help_text() {
    return R"(abidump - shows what a compiled C++ library contains: names, virtual tables, classes

  abidump FILE symbols [FILTER] [options]    names in the symbol table
  abidump FILE vtables [FILTER] [options]    virtual tables and the functions in their slots
  abidump FILE classes [FILTER] [options]    classes and their base classes
  abidump OLD diff NEW [FILTER] [options]    differences between two versions of a library
  abidump help | --help | --version

FILE is an ELF file (program, shared library, object file) or a static library; - is standard input.
FILTER is a regular expression that is searched for in the names. Options may stand anywhere; -- ends them.

  -i               upper and lower case are the same in the filter
  -F               the filter is plain text
  --json           one JSON document instead of lines
  --no-demangle    names as they are in the file

symbols
  --show-mangled   the name in the file in front of the readable one
  --details        size, kind, binding, visibility and section
  --sort KEY       address, name or size instead of the order of the file
  --defined, --undefined, --exported
                   only symbols of this kind
  --dynamic        the table for the dynamic loader instead of the full one
  --all            sections, source files, mapping marks and entries without a name as well

vtables
  --ids            the number of each slot
  --details        numbers, distances, addresses and the values in front of the slots
  --aliases        all names of a function that has several
  --undefined      the tables that are used, but defined in another library
  --all            construction tables and tables of tables (VTT) as well

classes
  --tree           the base classes of the base classes, indented

diff
  --breaking       only differences that break programs built with the old version

Exit status: 0 success (diff: no difference), 1 nothing found (diff: differences), 2 wrong use, unreadable
file or failed output, 3 not an ELF file, damaged or not supported.
)";
}

}  // namespace abidump
