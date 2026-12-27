#include "options.h"

#include <gtest/gtest.h>

using namespace hangman;

namespace {

using Arguments = std::vector<std::string>;

Options good(const Arguments& arguments) {
    const ParsedOptions parsed = parseOptions(arguments);
    EXPECT_EQ(parsed.error, "") << testing::PrintToString(arguments);
    return parsed.options;
}

void expectBad(const Arguments& arguments, const std::string& mentions) {
    const std::string error = parseOptions(arguments).error;
    EXPECT_NE(error.find(mentions), std::string::npos) << testing::PrintToString(arguments) << ": " << error;
}

} // namespace

TEST(Options, Defaults) {
    const Options options = good({});
    EXPECT_EQ(options.task, Task::Play);
    EXPECT_EQ(options.maxErrors, 6);
    EXPECT_FALSE(options.seed);
    EXPECT_FALSE(options.autoNextSeconds);
    EXPECT_TRUE(options.save);
    EXPECT_TRUE(options.repeatLostWords);
    EXPECT_FALSE(options.hideHint || options.mute || options.strictAccents || options.terminal);
}

TEST(Options, EveryOption) {
    const Options options = good({"--words", "my list.csv", "--category", "Animals", "--errors", "26", "--no-hint",
                                  "--min-length", "3", "--max-length=12", "--seed", "18446744073709551615",
                                  "--auto-next", "2.5", "--mute", "--no-save", "--no-repeat", "--strict-accents",
                                  "--terminal"});
    EXPECT_EQ(options.wordsPath, "my list.csv");
    EXPECT_EQ(options.category, "Animals");
    EXPECT_EQ(options.maxErrors, 26);
    EXPECT_TRUE(options.hideHint);
    EXPECT_EQ(options.minLength, 3);
    EXPECT_EQ(options.maxLength, 12);
    EXPECT_EQ(options.seed, 18446744073709551615u);
    EXPECT_DOUBLE_EQ(options.autoNextSeconds.value_or(0), 2.5);
    EXPECT_TRUE(options.mute);
    EXPECT_FALSE(options.save);
    EXPECT_FALSE(options.repeatLostWords);
    EXPECT_TRUE(options.strictAccents);
    EXPECT_TRUE(options.terminal);
}

TEST(Options, Tasks) {
    EXPECT_EQ(good({"--check", "a.csv"}).task, Task::Check);
    EXPECT_EQ(good({"--check=a=b.csv"}).checkPath, "a=b.csv");
    EXPECT_EQ(good({"--list-info"}).task, Task::ListInfo);
    EXPECT_EQ(good({"--help"}).task, Task::Help);
    EXPECT_EQ(good({"--version"}).task, Task::Version);
}

TEST(Options, NumbersAreChecked) {
    for (const char* value : {"0", "27", "-1", "+6", "6x", "", " 6", "0x6", "6.0", "99999999999999999999"}) {
        expectBad({"--errors", value}, "--errors needs");
    }
    good({"--errors", "1"});
    for (const char* option : {"--min-length", "--max-length"}) {
        expectBad({option, "0"}, "from 1 to 40");
        expectBad({option, "41"}, "from 1 to 40");
        good({option, "40"});
    }
    expectBad({"--min-length", "9", "--max-length", "8"}, "larger");
    expectBad({"--seed", "18446744073709551616"}, "--seed needs");
    expectBad({"--seed", "-1"}, "--seed needs");
    for (const char* value : {"0", "0.4", "3601", "nan", "inf", "1e1", "1,5", "1.2.3", ".", "-3", "1234567890123"}) {
        expectBad({"--auto-next", value}, "--auto-next needs");
    }
    EXPECT_DOUBLE_EQ(good({"--auto-next", "0.5"}).autoNextSeconds.value_or(0), 0.5);
}

TEST(Options, WrongUse) {
    expectBad({"--colour"}, "unknown argument \"--colour\"");
    expectBad({"words.csv"}, "unknown argument");
    expectBad({""}, "unknown argument");
    expectBad({"-h"}, "unknown argument");
    expectBad({"--word", "x"}, "unknown argument");
    expectBad({"--words"}, "needs a value");
    expectBad({"--words="}, "needs a value");
    expectBad({"--mute=1"}, "takes no value");
    expectBad({"--words", "-", "--terminal"}, "standard input");
    expectBad({"--check", "a.csv", "--list-info"}, "together");
    expectBad({"--list-info", "--check", "a.csv"}, "together");
    expectBad({"\x1b[2J"}, "?[2J");
}

TEST(Options, HelpNamesEveryOption) {
    const std::string help = helpText();
    for (const char* option : {"--words", "--check", "--list-info", "--category", "--errors", "--no-hint", "--min-length",
                               "--max-length", "--seed", "--auto-next", "--mute", "--no-save", "--no-repeat",
                               "--strict-accents", "--terminal", "--help", "--version"}) {
        EXPECT_NE(help.find(option), std::string::npos) << option;
    }
}
