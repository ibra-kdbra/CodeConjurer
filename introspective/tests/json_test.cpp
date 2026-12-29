// The example that saves and reads objects as JSON.
#include "json.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace std::literals;

namespace {

enum class Colour { Red, Green };

struct Inner : introspective::Introspective<Inner> {
    MemDecl(a, int) = 1;
    FnDecl(operator==, (Inner const&) const -> bool) = default;
};
struct Base : introspective::Introspective<Base> {
    MemDecl(from_base, bool) = true;
    FnDecl(operator==, (Base const&) const -> bool) = default;
};
struct All : introspective::Introspective<All, Base> {
    MemDecl(number, double) = 0.1;
    MemDecl(small, std::uint8_t) = 7;
    MemDecl(large, std::int64_t) = std::numeric_limits<std::int64_t>::min();
    MemDecl(text, std::string) = "a \"b\" \\ \n \x01 \xC3\xA4 /";
    MemDecl(colour, Colour) = Colour::Green;
    MemDecl(maybe, std::optional<int>);
    MemDecl(list, std::vector<Inner>) = {Inner(), Inner()};
    MemDecl(flags, std::vector<bool>) = {true, false};
    MemDecl(map, std::map<std::string, std::vector<int>>) = {{"x", {1, 2}}, {"y", {}}};
    INTROSPECTIVE_NOTE(introspective::As<"class">);
    MemDecl(class_, Inner);
    MemDecl(static inline shared, int) = 5;
    MemDecl(static constexpr limit, int) = 5;
    FnDecl(operator==, (All const&) const -> bool) = default;
};
struct Tree : introspective::Introspective<Tree> {
    MemDecl(children, std::vector<Tree>);
};
struct Point {
    double x = 0, y = 0;
};

}  // namespace

INTROSPECT(Point, x, y);

namespace {

template <class Type>
std::string error_of(std::string_view text)
{
    Type value{};
    try {
        json::read(text, value);
    } catch (json::Error const& error) {
        return error.what();
    }
    return "no error";
}

template <class Type>
Type read(std::string_view text)
{
    Type value{};
    json::read(text, value);
    return value;
}

TEST(Json, WritesReadableText)
{
    EXPECT_EQ(json::write(Point{1, 2.5}), "{\n  \"x\": 1,\n  \"y\": 2.5\n}");
    EXPECT_EQ(json::write(std::vector<int>{1, 2}), "[\n  1,\n  2\n]");
    EXPECT_EQ(json::write(std::vector<int>()), "[]");
    EXPECT_EQ(json::write(std::map<std::string, int>()), "{}");
    EXPECT_EQ(json::write(std::vector<std::vector<int>>{{}, {}}), "[\n  [],\n  []\n]");
    EXPECT_EQ(json::write("\"\\\n\x1f"s), "\"\\\"\\\\\\u000a\\u001f\"");
    EXPECT_EQ(json::write(std::optional<int>()), "null");
    EXPECT_EQ(json::write(0.1), "0.1");
    EXPECT_EQ(json::write(std::uint8_t(7)), "7");
    EXPECT_THROW(json::write(std::numeric_limits<double>::infinity()), json::Error);
    EXPECT_THROW(json::write(std::numeric_limits<double>::quiet_NaN()), json::Error);
    std::string const all = json::write(All());
    EXPECT_NE(all.find("\"class\": {"), std::string::npos);
    EXPECT_NE(all.find("\"from_base\": true"), std::string::npos);
    EXPECT_EQ(all.find("shared"), std::string::npos);
    EXPECT_EQ(all.find("limit"), std::string::npos);
}

TEST(Json, ReadsWhatItHasWritten)
{
    All value;
    value.maybe = 5;
    value.list[1].a = -3;
    value.from_base = false;
    value.number = 5e-324;
    value.text = std::string("zero \0 byte", 11);
    EXPECT_EQ(read<All>(json::write(value)), value);
    for (double const number : {0.0, -0.0, 1e308, 1.0 / 3, 123456789012345680.0, 2.2250738585072014e-308})
        EXPECT_EQ(read<double>(json::write(number)), number);
    EXPECT_EQ(read<std::int64_t>("-9223372036854775808"), std::numeric_limits<std::int64_t>::min());
}

TEST(Json, KeepsWhatTheTextDoesNotMention)
{
    Point point{1, 2};
    json::read("{\"y\": 5}", point);
    EXPECT_EQ(point.x, 1);
    EXPECT_EQ(point.y, 5);
    EXPECT_THROW(json::read("{\"x\": 7, \"y\": }", point), json::Error);
    EXPECT_EQ(point.x, 1);  // an error changes nothing
}

TEST(Json, ReadsAllTexts)
{
    EXPECT_EQ(read<std::string>(R"( "\"\\\/\b\f\n\r\t" )"), "\"\\/\b\f\n\r\t");
    EXPECT_EQ(read<std::string>(R"("\u0041\u00e4\u20AC\uD83D\uDE00")"), "A\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80");
    EXPECT_EQ(read<std::string>(R"("\u0000")"), "\0"s);
    EXPECT_EQ(error_of<std::string>(R"("\uD83D")"), "line 1, column 4: the second half of a surrogate pair is missing");
    EXPECT_EQ(error_of<std::string>(R"("\uD83D\u0041")"),
              "line 1, column 4: the second half of a surrogate pair is missing");
    EXPECT_EQ(error_of<std::string>(R"("\uDE00")"), "line 1, column 4: the second half of a surrogate pair stands alone");
    EXPECT_EQ(error_of<std::string>(R"("\u12")"), "line 1, column 4: four hexadecimal digits expected behind \\u");
    EXPECT_EQ(error_of<std::string>(R"("\u-123")"), "line 1, column 4: four hexadecimal digits expected behind \\u");
    EXPECT_EQ(error_of<std::string>(R"("\x")"), "line 1, column 3: unknown character behind \\");
    EXPECT_EQ(error_of<std::string>("\"\\"), "line 1, column 3: unknown character behind \\");
    EXPECT_EQ(error_of<std::string>("\"a"), "line 1, column 3: the quotation mark at the end is missing");
    EXPECT_EQ(error_of<std::string>("\"a\nb\""),
              "line 1, column 3: a control character in a text has to be written as \\u");
    EXPECT_EQ(error_of<std::string>("a"), "line 1, column 1: text in quotation marks expected");
}

TEST(Json, ReadsOnlyRealNumbers)
{
    EXPECT_EQ(read<double>("-1.5e+2"), -150);
    EXPECT_EQ(read<double>("1E2"), 100);
    EXPECT_EQ(read<int>("-0"), 0);
    for (char const* const wrong : {"01", "+1", "1.", ".5", "1e", "0x10", "inf", "nan", "-", "--1", "", "1 2", "1,"})
        EXPECT_NE(error_of<double>(wrong), "no error") << wrong;
    EXPECT_EQ(error_of<int>("1.5"), "line 1, column 1: whole number expected");
    EXPECT_EQ(error_of<int>("1e2"), "line 1, column 1: whole number expected");
    EXPECT_EQ(error_of<unsigned>("-1"), "line 1, column 1: whole number expected");
    EXPECT_EQ(error_of<std::uint8_t>("256"), "line 1, column 1: the number 256 does not fit into this variable");
    EXPECT_EQ(error_of<double>("1e999"), "line 1, column 1: the number 1e999 does not fit into this variable");
    // Numbers next to 0 become 0, however they are written; large ones are an error.
    std::string const zeros(400, '0');
    for (std::string const& tiny : {"1e-999"s, "5e-3201"s, "0." + zeros + "1", "123.5e-400"s, "1e-99999999999999999999"s,
                                    "0." + zeros + "1e10", "1" + zeros + "e-900"}) {
        EXPECT_EQ(read<double>(tiny), 0) << tiny;
        EXPECT_TRUE(std::signbit(read<double>("-" + tiny))) << tiny;
    }
    EXPECT_EQ(read<float>("1e-60"), 0.0F);
    EXPECT_EQ(read<double>("0e999"), 0);
    EXPECT_EQ(read<double>("0." + zeros + "1e401"), 1);
    EXPECT_EQ(read<double>("1" + zeros + "e-400"), 1);
    for (std::string const& large : {"1e309"s, "1" + zeros, "0.001e400"s, "1e99999999999999999999"s, "1" + zeros + "e-10"})
        EXPECT_NE(error_of<double>(large).find("does not fit into this variable"), std::string::npos) << large;
    EXPECT_NE(error_of<float>("1e60"), "no error");
    EXPECT_EQ(error_of<bool>("1"), "line 1, column 1: true or false expected");
    EXPECT_EQ(error_of<bool>("truee"), "line 1, column 5: the text goes on after the end of the value");
}

TEST(Json, ExplainsMistakesInTheStructure)
{
    EXPECT_EQ(error_of<Point>("{\n  \"x\": 1,\n  \"z\": 2\n}"), "line 3, column 3: Point has no variable 'z'");
    EXPECT_EQ(error_of<Point>("{\"x\": 1, \"x\": 2}"), "line 1, column 10: the name 'x' is there twice");
    EXPECT_EQ(error_of<Point>("{\"x\" 1}"), "line 1, column 6: ':' expected");
    EXPECT_EQ(error_of<Point>("{\"x\": 1"), "line 1, column 8: ',' or '}' expected");
    EXPECT_EQ(error_of<Point>("{\"x\": 1,}"), "line 1, column 9: text in quotation marks expected");
    EXPECT_EQ(error_of<Point>("[]"), "line 1, column 1: '{' expected");
    EXPECT_EQ(error_of<Point>(""), "line 1, column 1: '{' expected");
    EXPECT_EQ(error_of<All>("{\"limit\": 1}"), "line 1, column 2: All has no variable 'limit'");
    EXPECT_EQ((error_of<std::map<std::string, int>>("{\"a\": 1, \"a\": 1}")),
              "line 1, column 10: the name 'a' is there twice");
    EXPECT_EQ(error_of<std::vector<int>>("[1 2]"), "line 1, column 4: ',' or ']' expected");
    EXPECT_EQ(read<std::vector<int>>(" [ 1 , 2 ] \r\n\t").size(), 2U);
}

TEST(Json, LimitsTheDepth)
{
    std::string text;
    for (int i = 0; i < 100000; ++i)
        text += "{\"children\":[";
    EXPECT_NE(error_of<Tree>(text).find("more than 200 lists inside of each other"), std::string::npos);
    EXPECT_EQ(read<Tree>("{\"children\": [{}, {\"children\": [{}]}]}").children[1].children.size(), 1U);
}

}  // namespace
