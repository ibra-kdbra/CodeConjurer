#include "common/text.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <locale>
#include <random>

namespace {

using namespace patterns;

TEST(Text, DecodesAndEncodesEveryLength) {
    const std::string text = "a\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80";
    const text::Decoded decoded = text::decode(text);
    EXPECT_EQ(decoded.characters, U"a\u00e4\u20ac\U0001F600");
    EXPECT_EQ(decoded.replaced, 0U);
    EXPECT_EQ(text::encode(decoded.characters), text);
    EXPECT_EQ(text::length(text), 4U);
}

TEST(Text, ReplacesInvalidBytes) {
    const struct {
        std::string bytes;
        std::u32string characters;
        std::size_t replaced;
    } cases[] = {
        {"a\xff" "b", U"a\uFFFDb", 1},               // never valid
        {"\x80", U"\uFFFD", 1},                      // continuation without a start
        {"\xc3", U"\uFFFD", 1},                      // cut off
        {"\xe2\x82", U"\uFFFD\uFFFD", 2},            // cut off after two bytes
        {"\xc0\xaf", U"\uFFFD\uFFFD", 2},            // longer than necessary
        {"\xed\xa0\x80", U"\uFFFD\uFFFD\uFFFD", 3},  // half of a surrogate pair
        {"\xf4\x90\x80\x80", U"\uFFFD\uFFFD\uFFFD\uFFFD", 4},  // above the last character
        {std::string("\0", 1), std::u32string(1, U'\0'), 0},
    };
    for (const auto& c : cases) {
        const text::Decoded decoded = text::decode(c.bytes);
        EXPECT_EQ(decoded.characters, c.characters);
        EXPECT_EQ(decoded.replaced, c.replaced);
        EXPECT_EQ(text::length(c.bytes), c.characters.size());
    }
    EXPECT_EQ(text::encode(U"\x110000"), text::encode(U"\uFFFD"));
}

TEST(Text, QuotesForMessages) {
    EXPECT_EQ(text::quoted("abc"), "\"abc\"");
    EXPECT_EQ(text::quoted(""), "\"\"");
    EXPECT_EQ(text::quoted("a\n\x1b\xff"), "\"a\\x0a\\x1b\\xff\"");
    EXPECT_EQ(text::quoted(std::string(1000, 'x'), 5), "\"xxxxx...\"");
    EXPECT_EQ(text::quoted("abcde", 5), "\"abcde\"");
}

TEST(Text, ReadsWholeNumbersOnly) {
    EXPECT_EQ(text::whole_number("12"), 12);
    EXPECT_EQ(text::whole_number("-7"), -7);
    EXPECT_EQ(text::whole_number("007"), 7);
    EXPECT_EQ(text::whole_number("9223372036854775807"), std::numeric_limits<long long>::max());
    EXPECT_EQ(text::whole_number("-9223372036854775808"), std::numeric_limits<long long>::min());
    for (const char* wrong : {"", "-", "12x", "x12", " 12", "12 ", "+1", "1.0", "--1", "9223372036854775808",
                              "-9223372036854775809", "99999999999999999999999"}) {
        EXPECT_FALSE(text::whole_number(wrong)) << wrong;
    }
}

TEST(Text, NumbersKeepTheirValue) {
    EXPECT_EQ(text::number(1.5), "1.5");
    EXPECT_EQ(text::number(10), "10");
    EXPECT_EQ(text::number(0.1), "0.1");
    EXPECT_EQ(text::number(-2), "-2");
    EXPECT_EQ(text::number(1.0 / 3), "0.3333333333333333");
    std::mt19937_64 random(1);
    for (int i = 0; i < 2000; ++i) {
        const double value = std::ldexp(static_cast<double>(random()), static_cast<int>(random() % 1200) - 600);
        EXPECT_EQ(text::real_number(text::number(value)), value);
    }
    for (const char* wrong : {"", "1x", "0x10", "1 2", "infinity", "--1"}) EXPECT_FALSE(text::real_number(wrong)) << wrong;
}

TEST(Text, OneDecimalPlace) {
    EXPECT_EQ(text::one_decimal(21), "21.0");
    EXPECT_EQ(text::one_decimal(-0.5), "-0.5");
    EXPECT_EQ(text::one_decimal(0.25), "0.3");
    EXPECT_EQ(text::one_decimal(-0.25), "-0.3");
    EXPECT_EQ(text::one_decimal(9.96), "10.0");
    EXPECT_EQ(text::one_decimal(-0.04), "0.0");
    EXPECT_EQ(text::one_decimal(-0.0), "0.0");
    EXPECT_EQ(text::one_decimal(1e15), "1000000000000000.0");
    for (const double wrong : {1e17, -1e17, std::nan(""), std::numeric_limits<double>::infinity()}) {
        EXPECT_THROW(text::one_decimal(wrong), std::invalid_argument);
    }
}

TEST(Text, SplitsJoinsAndCounts) {
    EXPECT_EQ(text::split("a,,b", ','), (std::vector<std::string>{"a", "", "b"}));
    EXPECT_EQ(text::split("", ','), std::vector<std::string>{""});
    EXPECT_EQ(text::joined({"a", "b"}), "a, b");
    EXPECT_EQ(text::joined({}), "");
    EXPECT_EQ(text::counted(0, "wagon"), "0 wagons");
    EXPECT_EQ(text::counted(1, "wagon"), "1 wagon");
    EXPECT_EQ(text::counted(2, "wagon"), "2 wagons");
}

TEST(Text, WrapsProse) {
    EXPECT_EQ(text::wrapped("one two  three", 9, 2), "  one two\n  three\n");
    EXPECT_EQ(text::wrapped("incomprehensible a", 5, 0), "incomprehensible\na\n");
    EXPECT_EQ(text::wrapped("", 10, 2), "");
    EXPECT_EQ(text::padded("\xc3\xa4", 3), "\xc3\xa4  ");
}

}  // namespace
