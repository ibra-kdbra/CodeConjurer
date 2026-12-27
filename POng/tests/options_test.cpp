#include "options.h"

#include <gtest/gtest.h>

using namespace pong;

namespace {

Options good(const std::vector<std::string>& arguments) {
    const ParsedOptions parsed = parseOptions(arguments);
    EXPECT_EQ(parsed.error, "");
    return parsed.options;
}

std::string bad(const std::vector<std::string>& arguments) {
    return parseOptions(arguments).error;
}

} // namespace

TEST(Options, Defaults) {
    const Options options = good({});
    EXPECT_EQ(options.task, Task::Play);
    EXPECT_EQ(options.game.control, Control::Mouse);
    EXPECT_FALSE(options.game.twoPlayers);
    EXPECT_EQ(options.game.level, Level::Normal);
    EXPECT_EQ(options.game.points, 5);
    EXPECT_TRUE(options.game.sound);
    EXPECT_FALSE(options.game.fullScreen);
    EXPECT_FALSE(options.hasSeed);
    EXPECT_EQ(options.controller, 0);
}

TEST(Options, EveryOption) {
    EXPECT_EQ(good({"mouse"}).game.control, Control::Mouse);
    EXPECT_EQ(good({"keyboard"}).game.control, Control::Keyboard);
    EXPECT_EQ(good({"joystick"}).game.control, Control::Joystick);
    EXPECT_TRUE(good({"--two-players"}).game.twoPlayers);
    EXPECT_EQ(good({"--level", "easy"}).game.level, Level::Easy);
    EXPECT_EQ(good({"--level", "normal"}).game.level, Level::Normal);
    EXPECT_EQ(good({"--level=hard"}).game.level, Level::Hard);
    EXPECT_EQ(good({"--points", "1"}).game.points, 1);
    EXPECT_EQ(good({"--points=99"}).game.points, 99);
    EXPECT_TRUE(good({"--fullscreen"}).game.fullScreen);
    EXPECT_FALSE(good({"--mute"}).game.sound);
    EXPECT_EQ(good({"--seed", "18446744073709551615"}).game.seed, 18446744073709551615U);
    EXPECT_TRUE(good({"--seed", "0"}).hasSeed);
    EXPECT_EQ(good({"--list-joysticks"}).task, Task::ListControllers);
    EXPECT_EQ(good({"--simulate", "-"}).task, Task::Simulate);
    EXPECT_EQ(good({"--simulate", "game.txt"}).simulation, "game.txt");
    EXPECT_EQ(good({"--help"}).task, Task::Help);
    EXPECT_EQ(good({"--version"}).task, Task::Version);
    EXPECT_EQ(good({"--help", "whatever"}).task, Task::Help);
}

TEST(Options, TheOrderDoesNotMatter) {
    const Options options = good({"--points", "11", "keyboard", "--mute", "--two-players", "--seed", "3"});
    EXPECT_EQ(options.game.control, Control::Keyboard);
    EXPECT_EQ(options.game.points, 11);
    EXPECT_FALSE(options.game.sound);
    EXPECT_TRUE(options.game.twoPlayers);
    EXPECT_EQ(options.game.seed, 3U);
}

TEST(Options, ChoosingAControllerMeansPlayingWithIt) {
    EXPECT_EQ(good({"--joystick", "1"}).game.control, Control::Joystick);
    EXPECT_EQ(good({"joystick", "--joystick", "2"}).controller, 2);
    EXPECT_NE(bad({"mouse", "--joystick", "1"}), "");
    EXPECT_NE(bad({"--joystick", "1", "keyboard"}), "");
}

TEST(Options, WrongWords) {
    for (const char* word : {"Joystick", "joystik", "Mouse", "mous", "mouse ", "", "-", "-h", "help", "5", "--"}) {
        EXPECT_NE(bad({word}), "") << word;
    }
    for (const char* option : {"--Mute", "--mut", "--level-easy", "--twoplayers", "--full-screen"}) {
        EXPECT_NE(bad({option}).find(option), std::string::npos) << option;
    }
    EXPECT_NE(bad({"mouse", "keyboard"}), "");
    EXPECT_NE(bad({"mouse", "mouse"}), "");
    EXPECT_NE(bad({"--mute=yes"}), "");
    EXPECT_NE(bad({"--list-joysticks", "--simulate", "x"}), "");
    EXPECT_EQ(bad({"a\x1b[31m\nb"}), "unknown argument \"a?[31m?b\"");
}

TEST(Options, TextForMessages) {
    EXPECT_EQ(printable("straße.txt\t\x7f"), "straße.txt??");
    EXPECT_EQ(printable("a\u009b31mb"), "a?31mb") << "a control sequence can also begin with this single character";
    EXPECT_EQ(printable("\xc2"), "\xc2");
    EXPECT_EQ(printable("abcdef", 6), "abcdef");
    EXPECT_EQ(printable("abcdef", 5), "abcde...");
    EXPECT_EQ(printable("abcäf", 4), "abcä...") << "never half a character";
    EXPECT_EQ(printable(""), "");
}

TEST(Options, WrongValues) {
    for (const char* option : {"--level", "--points", "--seed", "--joystick", "--simulate"}) {
        EXPECT_EQ(bad({option}), std::string(option) + " needs a value");
        EXPECT_NE(bad({option, ""}), "") << option;
    }
    for (const char* value : {"0", "100", "-1", "+5", " 5", "5 ", "5x", "five", "5.0", "0x5", "99999999999999999999"}) {
        EXPECT_NE(bad({"--points", value}), "") << value;
    }
    for (const char* value : {"-1", "18446744073709551616", "1e3", "184467440737095516150"}) {
        EXPECT_NE(bad({"--seed", value}), "") << value;
    }
    EXPECT_NE(bad({"--level", "Easy"}), "");
    EXPECT_NE(bad({"--joystick", "-1"}), "");
    EXPECT_NE(bad({"--joystick", "first"}), "");
}

TEST(Options, TheUsageNamesEveryOption) {
    const std::string text = usage();
    for (const char* option : {"mouse", "keyboard", "joystick", "--two-players", "--level", "--points", "--fullscreen",
                               "--mute", "--seed", "--list-joysticks", "--joystick N", "--simulate", "--help",
                               "--version"}) {
        EXPECT_NE(text.find(option), std::string::npos) << option;
    }
}
