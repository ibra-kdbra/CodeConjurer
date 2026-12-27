#include "options.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <sstream>

using namespace snake;

namespace {

std::optional<Options> read(const std::vector<std::string>& arguments, std::string* message = nullptr)
{
    std::ostringstream errors;
    const auto options = read_options(arguments, errors);
    if (message != nullptr)
        *message = errors.str();
    return options;
}

} // namespace

TEST(Options, Good)
{
    const auto nothing = read({});
    ASSERT_TRUE(nothing);
    EXPECT_FALSE(nothing->seed || nothing->field || nothing->steps_per_second || nothing->simulate);
    const auto all = read({"--seed", "18446744073709551615", "--size=5x200", "--speed", "60", "--wrap", "--mute", "--simulate",
                           "udlr.", "--name", "mira"});
    ASSERT_TRUE(all);
    EXPECT_EQ(all->seed, UINT64_MAX);
    EXPECT_EQ(all->field->width, 5);
    EXPECT_EQ(all->field->height, 200);
    EXPECT_EQ(all->steps_per_second, 60);
    EXPECT_TRUE(all->open_edges && all->mute);
    EXPECT_EQ(all->simulate, "udlr.");
    EXPECT_EQ(all->name, "mira");
    EXPECT_EQ(read({"--simulate", ""})->simulate, "");
}

TEST(Options, Wrong)
{
    const std::vector<std::vector<std::string>> wrong = {
        {"--size", "4x5"},  {"--size", "5x201"}, {"--size", "5"},      {"--size", "x"},      {"--size", "5x5x5"},
        {"--size", "-5x5"}, {"--size"},          {"--speed", "0"},     {"--speed", "61"},    {"--speed", "1.5"},
        {"--seed", "-1"},   {"--seed", "1e3"},   {"--seed", ""},       {"--seed", "18446744073709551616"},
        {"--simulate", "udx"}, {"--wrap=1"},     {"--sizes", "5x5"},   {"play"},             {""},
    };
    for (const auto& arguments : wrong) {
        std::string message;
        EXPECT_FALSE(read(arguments, &message)) << arguments.front() << (arguments.size() > 1 ? arguments[1] : "");
        EXPECT_EQ(message.rfind("snake: ", 0), 0u);
    }
}

TEST(Options, HelpNamesEveryOption)
{
    std::ostringstream text;
    print_help(text);
    for (const char* option :
         {"--help", "--version", "--seed", "--size", "--speed", "--wrap", "--mute", "--simulate", "--name"})
        EXPECT_NE(text.str().find(option), std::string::npos) << option;
    std::istringstream lines(text.str());
    for (std::string line; std::getline(lines, line);)
        EXPECT_LE(line.size(), 80u) << line;
}
