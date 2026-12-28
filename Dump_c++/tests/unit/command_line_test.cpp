#include "command_line.h"

#include <gtest/gtest.h>

namespace abidump {
namespace {

using Command = CommandLine::Command;

std::string error_of(const std::vector<std::string>& arguments) {
    try {
        parse_command_line(arguments);
    } catch (const UsageError& error) {
        return error.what();
    }
    return "";
}

TEST(CommandLine, Forms) {
    CommandLine line = parse_command_line({"lib.so", "symbols"});
    EXPECT_EQ(line.command, Command::symbols);
    EXPECT_EQ(line.file, "lib.so");
    EXPECT_FALSE(line.filter);
    line = parse_command_line({"lib.so", "vtables", "Car"});
    EXPECT_EQ(line.command, Command::vtables);
    EXPECT_EQ(line.filter, "Car");
    EXPECT_EQ(parse_command_line({"-", "classes"}).file, "-");
    line = parse_command_line({"old.so", "diff", "new.so", "Car"});
    EXPECT_EQ(line.command, Command::diff);
    EXPECT_EQ(line.file, "old.so");
    EXPECT_EQ(line.new_file, "new.so");
    EXPECT_EQ(line.filter, "Car");
    EXPECT_EQ(parse_command_line({"old.so", "diff", "-"}).new_file, "-");
}

TEST(CommandLine, HelpAndVersion) {
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"help"}, {"--help"}, {"-h"}, {"lib.so", "symbols", "--help"}, {"lib.so", "--help"}}) {
        EXPECT_EQ(parse_command_line(arguments).command, Command::help);
    }
    EXPECT_EQ(parse_command_line({"--version"}).command, Command::version);
    EXPECT_EQ(parse_command_line({"help", "symbols"}).file, "help") << "a file may have this name";
    EXPECT_EQ(parse_command_line({"lib.so", "symbols", "--", "--help"}).filter, "--help");
}

TEST(CommandLine, OptionsStandAnywhere) {
    const std::vector<std::vector<std::string>> orders = {
        {"lib.so", "vtables", "Car", "--ids", "-i"}, {"lib.so", "vtables", "--ids", "Car", "-i"}, {"lib.so", "vtables", "--ids", "-i", "Car"},
        {"--ids", "lib.so", "-i", "vtables", "Car"}, {"-i", "--ids", "--", "lib.so", "vtables", "Car"}};
    for (const std::vector<std::string>& arguments : orders) {
        const CommandLine line = parse_command_line(arguments);
        EXPECT_EQ(line.file, "lib.so");
        EXPECT_EQ(line.filter, "Car");
        EXPECT_TRUE(line.tables.numbers);
        EXPECT_TRUE(line.ignore_case);
    }
}

TEST(CommandLine, NamesThatBeginWithADash) {
    const CommandLine line = parse_command_line({"--no-demangle", "--", "-lib.so", "symbols", "-x"});
    EXPECT_EQ(line.file, "-lib.so");
    EXPECT_EQ(line.filter, "-x");
    EXPECT_TRUE(line.no_demangle);
    EXPECT_EQ(parse_command_line({"lib.so", "symbols", "--", "--"}).filter, "--");
    EXPECT_EQ(parse_command_line({"lib.so", "symbols", "-"}).filter, "-");
}

TEST(CommandLine, EveryOption) {
    CommandLine line = parse_command_line({"f", "symbols", "-F", "--json", "--show-mangled", "--details", "--all", "--dynamic", "--defined", "--exported"});
    EXPECT_TRUE(line.plain_text && line.json && line.symbols.show_mangled && line.symbols.details && line.symbols.all && line.symbols.dynamic &&
                line.symbols.only_defined && line.symbols.only_exported);
    EXPECT_TRUE(parse_command_line({"f", "symbols", "--undefined"}).symbols.only_undefined);
    line = parse_command_line({"f", "vtables", "--details", "--aliases", "--undefined", "--all"});
    EXPECT_TRUE(line.tables.details && line.tables.aliases && line.tables.undefined && line.tables.all);
    EXPECT_FALSE(line.tables.numbers);
    EXPECT_TRUE(parse_command_line({"f", "classes", "--tree"}).classes.tree);
    EXPECT_TRUE(parse_command_line({"f", "diff", "g", "--breaking"}).compare.only_breaking);
    EXPECT_EQ(parse_command_line({"f", "symbols"}).symbols.order, SymbolOptions::Order::file);
    EXPECT_EQ(parse_command_line({"f", "symbols", "--sort", "address"}).symbols.order, SymbolOptions::Order::address);
    EXPECT_EQ(parse_command_line({"f", "symbols", "--sort=name"}).symbols.order, SymbolOptions::Order::name);
    EXPECT_EQ(parse_command_line({"--sort", "size", "f", "symbols"}).symbols.order, SymbolOptions::Order::size);
}

TEST(CommandLine, EveryOptionIsInTheHelp) {
    const std::string help = help_text();
    for (const char* option : {"-i ", "-F ", "--json", "--no-demangle", "--show-mangled", "--dynamic", "--defined", "--exported", "--undefined", "--details",
                               "--all", "--ids", "--aliases", "--tree", "--breaking", "--sort", "--help", "--version", " -- "}) {
        EXPECT_NE(help.find(option), std::string::npos) << option;
    }
}

TEST(CommandLine, ErrorsNameTheArgument) {
    EXPECT_EQ(error_of({}), "the name of a file is missing");
    EXPECT_EQ(error_of({"--ids"}), "the name of a file is missing");
    EXPECT_EQ(error_of({"lib.so"}), "the subcommand is missing: symbols, vtables, classes or diff");
    EXPECT_EQ(error_of({"lib.so", "symbol"}), "there is no subcommand 'symbol'; the subcommands are symbols, vtables, classes and diff");
    EXPECT_EQ(error_of({"lib.so", ""}), "there is no subcommand ''; the subcommands are symbols, vtables, classes and diff");
    EXPECT_EQ(error_of({"symbols", "lib.so"}), "there is no subcommand 'lib.so'; the subcommands are symbols, vtables, classes and diff");
    EXPECT_EQ(error_of({"lib.so", "symbols", "a", "b"}), "there is one argument too many: 'b'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "a", "--details", "b"}), "there is one argument too many: 'b'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--detail"}), "there is no option '--detail'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "-x\x1b"}), "there is no option '-x\\x1b'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--ids"}), "the option --ids does not belong to symbols");
    EXPECT_EQ(error_of({"lib.so", "vtables", "--sort", "name"}), "the option --sort does not belong to vtables");
    EXPECT_EQ(error_of({"lib.so", "vtables", "--sort=name"}), "the option --sort does not belong to vtables");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--sort"}), "--sort needs a word behind it: address, name or size");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--sort", "color"}), "--sort knows address, name and size, but not 'color'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--sort="}), "--sort knows address, name and size, but not ''");
    EXPECT_EQ(error_of({"old.so", "diff"}), "diff needs the name of the new file");
    EXPECT_EQ(error_of({"-", "diff", "-"}), "standard input can only be one of the two files");
    EXPECT_EQ(error_of({"old.so", "diff", "new.so", "a", "b"}), "there is one argument too many: 'b'");
    EXPECT_EQ(error_of({"lib.so", "symbols", "--undefined", "--exported"}), "--undefined cannot be used together with --defined or --exported");
}

}  // namespace
}  // namespace abidump
