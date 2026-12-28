// How a command line is taken apart.
#include "ui/commands.hpp"

#include <gtest/gtest.h>

#include <random>

#include "support/pty_program.hpp"

namespace {

using namespace ui;
using Words = std::vector<std::string>;

TEST(CommandLineOfTheManager, TheArgumentIsEverythingAfterTheFirstSpace) {
    EXPECT_EQ(parse_line("rename my new file").name, "rename");
    EXPECT_EQ(parse_line("rename my new file").argument, "my new file");
    EXPECT_EQ(parse_line("  rename  two  ").name, "rename");
    EXPECT_EQ(parse_line("  rename  two  ").argument, " two  ");
    EXPECT_EQ(parse_line("rm").argument, std::nullopt);
    EXPECT_EQ(parse_line("rename ").argument, "");
    EXPECT_EQ(parse_line("").name, "");
    EXPECT_EQ(parse_line("   ").name, "");
}

TEST(CommandLineOfTheManager, QuotationMarksAroundTheWhole) {
    EXPECT_EQ(unquoted("\" a \""), " a ");
    EXPECT_EQ(unquoted("' a '"), " a ");
    EXPECT_EQ(unquoted("\"a"), "\"a");
    EXPECT_EQ(unquoted("\""), "\"");
    EXPECT_EQ(unquoted("\"a'"), "\"a'");
    EXPECT_EQ(unquoted("it's"), "it's");
    for (const char* name : {"a", " a", "a ", "\"a\"", "'a'", "\"", "it's", "a b", " \" ", "\"\"", "\"a\" b", ""}) {
        EXPECT_EQ(unquoted(quoted(name)), name);
    }
    EXPECT_EQ(quoted("a b"), "a b") << "no more than necessary";
}

TEST(CommandLineOfTheManager, WordsAsInAShell) {
    EXPECT_EQ(split_words("vi -c 'set nu' \"a \\\"b\\\"\" c\\ d"), (Words{"vi", "-c", "set nu", "a \"b\"", "c d"}));
    EXPECT_EQ(split_words("  a\t b  "), (Words{"a", "b"}));
    EXPECT_EQ(split_words("''"), Words{""});
    EXPECT_EQ(split_words(""), Words{});
    EXPECT_EQ(split_words("$HOME *.c `x`"), (Words{"$HOME", "*.c", "`x`"})) << "no variables, no wildcards";
    EXPECT_EQ(split_words("'a"), std::nullopt);
    EXPECT_EQ(split_words("\"a"), std::nullopt);
    EXPECT_EQ(split_words("a\\"), std::nullopt);
}

TEST(CommandLineOfTheManager, WordsComparedWithARealShell) {
    std::mt19937 random(3);
    int compared = 0;
    std::string script;
    std::string expected;
    for (int round = 0; round < 3000; ++round) {
        std::string text;
        for (unsigned count = random() % 12; count > 0; --count) text += std::string("ab  '\"\\'\"")[random() % 9];
        const auto words = split_words(text);
        if (!words) continue;
        script += "printf '<%s>' -- " + text + "\necho\n";
        expected += "<-->";
        for (const std::string& word : *words) expected += "<" + word + ">";
        expected += "\n";
        ++compared;
    }
    EXPECT_GT(compared, 500);
    test::ProgramSetup setup;
    setup.arguments = {"/bin/sh"};
    // With "--" as the first word, printf is not confused by an empty list.
    std::string all;
    for (std::size_t begin = 0; begin < script.size();) {
        std::size_t end = script.find("\necho\n", std::min(begin + 20000, script.size() - 6)) + 6;
        const test::Output output = test::run(setup, script.substr(begin, end - begin));
        ASSERT_EQ(output.err, "");
        all += output.out;
        begin = end;
    }
    EXPECT_EQ(all, expected);
}

TEST(Commands, AreFoundUnderAllTheirNames) {
    for (const char* name : {"q", "quit", "exit"}) EXPECT_EQ(find_command(name)->id, CommandId::quit);
    for (const char* name : {"rm", "remove"}) EXPECT_EQ(find_command(name)->id, CommandId::trash);
    EXPECT_EQ(find_command("delete")->id, CommandId::remove);
    EXPECT_EQ(find_command("rename")->id, CommandId::rename);
    EXPECT_EQ(find_command("RM"), nullptr);
    EXPECT_EQ(find_command(""), nullptr);
}

TEST(Commands, SimilarNames) {
    EXPECT_EQ(similar_command("renmae"), "rename");
    EXPECT_EQ(similar_command("renam"), "rename");
    EXPECT_EQ(similar_command("mkdri"), "mkdir");
    EXPECT_EQ(similar_command("chmdo"), "chmod");
    EXPECT_EQ(similar_command("r"), "rm");
    EXPECT_EQ(similar_command("xyzzy"), "");
    EXPECT_EQ(similar_command(""), "");
    EXPECT_EQ(similar_command(std::string(100000, 'a')), "");
}

TEST(Commands, TheHelpNamesAll) {
    std::string text;
    for (const std::string& line : help_lines(false)) text += line + "\n";
    for (const Command& command : commands()) {
        EXPECT_NE(text.find("  " + std::string(command.name)), std::string::npos) << command.name;
        for (const auto other : command.others) EXPECT_NE(text.find(other), std::string::npos) << other;
    }
    EXPECT_EQ(text.find("switched off"), std::string::npos);
    text.clear();
    for (const std::string& line : help_lines(true)) text += line + "\n";
    EXPECT_NE(text.find("switched off"), std::string::npos);
}

}  // namespace
