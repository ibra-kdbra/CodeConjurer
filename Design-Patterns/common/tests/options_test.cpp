#include "common/errors.hpp"
#include "common/options.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

namespace {

using patterns::Option;
using patterns::Options;
using patterns::UsageError;
using support::contains;
using support::message_of;

const std::vector<Option> known = {
    Option::number("width", "columns", {1, 100}).with_default("9"),
    Option::number("amount", "money", {0, 50}).repeated(),
    Option::text("text", "TEXT", "words"),
    Option::flag("table", "a table"),
};

std::string error(const std::vector<std::string>& arguments) {
    return message_of<UsageError>([&] { Options::parse(known, arguments); });
}

TEST(OptionsTest, ReadsBothForms) {
    const Options options = Options::parse(known, {"--width", "12", "--text=a=b", "--table", "--amount=1", "--amount", "2"});
    EXPECT_EQ(options.number("width"), 12);
    EXPECT_EQ(options.text("text"), "a=b");
    EXPECT_TRUE(options.given("table"));
    EXPECT_EQ(options.all("amount"), (std::vector<std::string>{"1", "2"}));
}

TEST(OptionsTest, DefaultsAreNotGiven) {
    const Options options = Options::parse(known, {});
    EXPECT_EQ(options.number("width"), 9);
    EXPECT_FALSE(options.given("width"));
    EXPECT_FALSE(options.given("table"));
    EXPECT_TRUE(options.all("amount").empty());
    EXPECT_THROW(options.text("text"), std::logic_error);
}

TEST(OptionsTest, AnEmptyTextIsAValue) {
    EXPECT_TRUE(Options::parse(known, {"--text", ""}).given("text"));
    EXPECT_EQ(Options::parse(known, {"--text="}).text("text"), "");
    EXPECT_EQ(Options::parse(known, {"--text", "--table"}).text("text"), "--table");
}

TEST(OptionsTest, NumbersAreCheckedAsAWhole) {
    for (const char* wrong : {"12x", "", "0", "101", "-5", "1.5", " 7", "99999999999999999999"}) {
        const std::string message = error({"--width", wrong});
        EXPECT_TRUE(contains(message, "--width")) << message;
        EXPECT_TRUE(contains(message, std::string("\"") + wrong + "\"")) << message;
        EXPECT_TRUE(contains(message, "1 to 100")) << message;
    }
    EXPECT_EQ(Options::parse(known, {"--width", "1"}).number("width"), 1);
    EXPECT_EQ(Options::parse(known, {"--width", "100"}).number("width"), 100);
}

TEST(OptionsTest, RefusesEverythingElse) {
    EXPECT_TRUE(contains(error({"--height", "3"}), "unknown option \"--height\""));
    EXPECT_TRUE(contains(error({"--width"}), "needs a value"));
    EXPECT_TRUE(contains(error({"--table=yes"}), "takes no value"));
    EXPECT_TRUE(contains(error({"--width", "1", "--width", "2"}), "given twice"));
    EXPECT_TRUE(contains(error({"--table", "--table"}), "given twice"));
    EXPECT_TRUE(contains(error({"more"}), "unexpected argument \"more\""));
    EXPECT_TRUE(contains(error({"-w"}), "unexpected argument"));
    EXPECT_TRUE(contains(error({""}), "unexpected argument"));
    EXPECT_TRUE(contains(error({"--"}), "unknown option"));
}

TEST(OptionsTest, ReadsPairs) {
    using Pair = std::pair<int, int>;
    const auto read = [](const std::string& value) { return patterns::checked_pair("coins", value, 'x', {1, 200}, {0, 9}); };
    EXPECT_EQ(read("25x3"), (Pair{25, 3}));
    EXPECT_EQ(read("200x0"), (Pair{200, 0}));
    EXPECT_EQ(read("1x9"), (Pair{1, 9}));
    for (const char* wrong : {"", "x", "4", "4x", "x3", "0x3", "201x3", "4x10", "4x3x2", "4X3", " 4x3", "4x-3"}) {
        const std::string message = message_of<UsageError>([&] { read(wrong); });
        EXPECT_TRUE(contains(message, "--coins")) << message;
        EXPECT_TRUE(contains(message, "A from 1 to 200 and B from 0 to 9")) << message;
    }
}

TEST(OptionsTest, DescribesThemselves) {
    const std::string text = patterns::describe(known);
    EXPECT_TRUE(contains(text, "  --width N    columns (1 to 100, default: 9)\n")) << text;
    EXPECT_TRUE(contains(text, "  --amount N   money (0 to 50, may be repeated)\n")) << text;
    EXPECT_TRUE(contains(text, "  --table      a table\n")) << text;
}

}  // namespace
