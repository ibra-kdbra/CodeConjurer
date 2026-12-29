#include "core/text.hpp"

#include <gtest/gtest.h>

using namespace cgen;

TEST(Text, ValidLines) {
    for (const std::string text : {"", "a", "José Ñandú & Söhne <mail@example.org>", "€ 日本語 😀", "~ \\ ' \" ` $(id) %s"}) {
        EXPECT_FALSE(problem_with_line(text, 1000).has_value()) << text;
    }
}

TEST(Text, InvalidUtf8) {
    // Lone and missing continuation, too long forms, surrogate, above U+10FFFF, unused bytes.
    for (const std::string text : {"\x80", "\xc3", "\xe2\x82", "\xc0\xaf", "\xc1\xbf", "\xe0\x80\xaf", "\xf0\x80\x80\xaf",
                                   "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xff", "a\xc3(b"}) {
        EXPECT_EQ(problem_with_line(text, 1000).value_or(""), "it is not valid UTF-8") << printable(text);
    }
    EXPECT_FALSE(problem_with_line("\xed\x9f\xbf\xee\x80\x80\xf4\x8f\xbf\xbf", 1000).has_value());
}

TEST(Text, ControlCharacters) {
    for (int c = 1; c < 0x20; ++c) {
        EXPECT_TRUE(problem_with_line(std::string(1, static_cast<char>(c)), 10).has_value()) << c;
    }
    EXPECT_TRUE(problem_with_line(std::string(1, '\0'), 10).has_value());
    for (const std::string text : {"\x7f", "\xc2\x85", "\xe2\x80\xa8", "\xe2\x80\xae", "\xe2\x81\xa6"}) {
        EXPECT_TRUE(problem_with_line(text, 10).has_value()) << printable(text);
    }
}

TEST(Text, Length) {
    EXPECT_FALSE(problem_with_line(std::string(1000, 'x'), 1000).has_value());
    EXPECT_TRUE(problem_with_line(std::string(1001, 'x'), 1000).has_value());
}

TEST(Text, Printable) {
    EXPECT_EQ(printable("a\x1b[1mb\n\xff\xc2\x9b"), "a\\x1b[1mb\\x0a\\xff\\xc2\\x9b");
    EXPECT_EQ(printable("Größe"), "Größe");
    EXPECT_EQ(quoted("x"), "'x'");
}

TEST(Text, TrimAndCase) {
    EXPECT_EQ(trim(" \t a b \r"), "a b");
    EXPECT_EQ(trim("  "), "");
    EXPECT_EQ(to_lower("AbZ-Ä"), "abz-Ä");
    EXPECT_EQ(to_upper("abz_9"), "ABZ_9");
}
