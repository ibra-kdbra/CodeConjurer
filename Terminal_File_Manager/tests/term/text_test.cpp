#include "term/text.hpp"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <cstdio>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace term;

const std::string wide = "日本語";

TEST(Text, WidthIsCountedInColumns) {
    EXPECT_EQ(width_of("größe"), 5);
    EXPECT_EQ(width_of(wide), 6);
    EXPECT_EQ(width_of("größe-日本語.txt"), 16);
    EXPECT_EQ(width_of("e\xCC\x81"), 1);  // e and a combining accent
    EXPECT_EQ(width_of(""), 0);
    EXPECT_EQ(width_of("\xF0\x9F\x98\x80"), 2);  // U+1F600
}

TEST(Text, ControlCharactersBecomeVisible) {
    EXPECT_EQ(visible("a\nb"), "a␊b");
    EXPECT_EQ(visible("\x1b[31mred"), "␛[31mred");
    EXPECT_EQ(visible(std::string_view("\0", 1)), "␀");
    EXPECT_EQ(visible("\x7f"), "␡");
    EXPECT_EQ(visible("\xC2\x9B"), "<U+009B>");  // the one-character form of ESC [
}

TEST(Text, CharactersThatChangeTheDirectionAreSpelledOut) {
    EXPECT_EQ(visible("a\xE2\x80\xAE" "b"), "a<U+202E>b");
    EXPECT_EQ(visible("\xE2\x81\xA6"), "<U+2066>");
    EXPECT_EQ(visible("\xE2\x80\x8B"), "<U+200B>");  // a space without width
    EXPECT_EQ(visible("\xEF\xBB\xBF"), "<U+FEFF>");
}

// The invisible format characters of the Unicode character database, except the two joiners that belong to letters.
TEST(Text, NoInvisibleCharacterIsPassedOn) {
    const std::vector<std::pair<int, int>> invisible = {{0x80, 0x9F},     {0xAD, 0xAD},     {0x61C, 0x61C},   {0x180E, 0x180E},
                                                        {0x200B, 0x200B}, {0x200E, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F},
                                                        {0xFEFF, 0xFEFF}, {0xFFF9, 0xFFFB}, {0xE0001, 0xE007F}};
    for (const auto& [first, last] : invisible) {
        for (int value = first; value <= last; ++value) {
            std::string text;
            if (value < 0x800) {
                text = {static_cast<char>(0xC0 | value >> 6), static_cast<char>(0x80 | (value & 63))};
            } else if (value < 0x10000) {
                text = {static_cast<char>(0xE0 | value >> 12), static_cast<char>(0x80 | (value >> 6 & 63)),
                        static_cast<char>(0x80 | (value & 63))};
            } else {
                text = {static_cast<char>(0xF0 | value >> 18), static_cast<char>(0x80 | (value >> 12 & 63)),
                        static_cast<char>(0x80 | (value >> 6 & 63)), static_cast<char>(0x80 | (value & 63))};
            }
            char expected[16];
            std::snprintf(expected, sizeof expected, "<U+%04X>", static_cast<unsigned>(value));
            EXPECT_EQ(visible("a" + text), "a" + std::string(expected));
            EXPECT_EQ(width_of("a" + text), static_cast<int>(1 + std::string(expected).size()));
        }
    }
}

TEST(Text, InvalidBytesBecomeTheReplacementCharacter) {
    EXPECT_EQ(visible("a\xFFz"), "a\uFFFDz");
    EXPECT_EQ(visible("\xC3"), "\uFFFD");                          // cut off
    EXPECT_EQ(visible("\xC0\xAF"), "\uFFFD\uFFFD");                // "/" in an overlong form
    EXPECT_EQ(visible("\xED\xA0\x80"), "\uFFFD\uFFFD\uFFFD");      // half of a surrogate pair
    EXPECT_EQ(visible("\xF4\x90\x80\x80"), "\uFFFD\uFFFD\uFFFD\uFFFD");  // beyond U+10FFFF
}

TEST(Text, MarksStayWithTheirLetter) {
    EXPECT_EQ(clip("ae\xCC\x81z", 2), "ae\xCC\x81");
    EXPECT_EQ(visible("\xCC\x81"), "◌\xCC\x81");  // a mark without a letter
    std::string many = "e";
    for (int count = 0; count < 1000; ++count) many += "\xCC\x81";
    EXPECT_EQ(width_of(many), 1);
    EXPECT_LT(visible(many).size(), 20U);
}

TEST(Text, ACharacterThatTerminalsDrawInDifferentWidthsGetsItsPlainForm) {
    EXPECT_EQ(visible("\xE2\x9D\xA4\xEF\xB8\x8Fx"), "\xE2\x9D\xA4x");  // a heart with U+FE0F
    EXPECT_EQ(width_of("\xE2\x9D\xA4\xEF\xB8\x8Fx"), 2);
}

TEST(Text, WideCharactersAreNotCutInHalf) {
    EXPECT_EQ(clip(wide, 3), "日");
    EXPECT_EQ(clip(wide, 4), "日本");
    EXPECT_EQ(shorten(wide, 5, "…"), "日本…");
    EXPECT_EQ(shorten(wide, 4, "…"), "日…");
}

TEST(Text, ShortenedTextIsMarked) {
    EXPECT_EQ(shorten("administrator-of-things", 9, "…"), "administ…");
    EXPECT_EQ(shorten("administrator-of-things", 9, "+"), "administ+");
    EXPECT_EQ(shorten("short", 5, "…"), "short");
    EXPECT_EQ(shorten("short", 1, "…"), "…");
    EXPECT_EQ(shorten("short", 0, "…"), "");
    EXPECT_EQ(shorten("short", -3, "…"), "");
}

TEST(Text, ShortenedNamesKeepTheirEnding) {
    EXPECT_EQ(shorten_name("a-very-long-name-of-a-file.txt", 19, "…"), "a-very-long-na….txt");
    EXPECT_EQ(shorten_name("short.txt", 19, "…"), "short.txt");
    EXPECT_EQ(shorten_name(".configuration-of-something", 10, "…"), ".configur…");
    EXPECT_EQ(shorten_name("name.with-an-ending-that-is-long", 10, "…"), "name.with…");
    EXPECT_EQ(shorten_name("abcdef.txt", 5, "…"), "abcd…");
}

TEST(Text, PaddingCountsColumns) {
    EXPECT_EQ(pad_right("größe", 7), "größe  ");
    EXPECT_EQ(pad_left(wide, 7), " " + wide);
    EXPECT_EQ(pad_left("too long", 3), "too long");
}

TEST(Text, AsciiFormKeepsTheWidth) {
    EXPECT_EQ(to_ascii("größe"), "gr??e");
    EXPECT_EQ(to_ascii(wide), "??????");
    EXPECT_EQ(to_ascii("plain"), "plain");
}

TEST(Text, SearchIgnoresCaseAlsoOutsideAscii) {
    EXPECT_TRUE(contains_ignoring_case("GRÖSSE Übung", "übUNG"));
    EXPECT_TRUE(contains_ignoring_case("anything", ""));
    EXPECT_FALSE(contains_ignoring_case("abc", "abd"));
    EXPECT_TRUE(contains_ignoring_case("a\xFF" "B", "\xFF" "b"));
}

TEST(Text, FunctionsKeepTheirPromisesForRandomBytes) {
    std::mt19937 random(1);
    const std::string samples[] = {"a", "ß", "日", "\xCC\x81", "\x1b", "\xFF", "\xE2\x80\xAE", "\xF0\x9F\x98\x80", "\n", "."};
    for (int round = 0; round < 20000; ++round) {
        std::string bytes;
        const int length = static_cast<int>(random() % 12);
        for (int index = 0; index < length; ++index) {
            bytes += random() % 3 == 0 ? std::string(1, static_cast<char>(random())) : samples[random() % std::size(samples)];
        }
        const std::string shown = visible(bytes);
        ASSERT_TRUE(is_valid_utf8(shown));
        ASSERT_EQ(visible(shown), shown);
        ASSERT_EQ(width_of(shown), width_of(bytes));
        for (const char c : shown) ASSERT_TRUE(static_cast<unsigned char>(c) >= 0x20 && c != 0x7f);
        const int columns = static_cast<int>(random() % 10);
        ASSERT_LE(width_of(clip(bytes, columns)), columns);
        ASSERT_LE(width_of(shorten(bytes, columns, "…")), columns);
        ASSERT_LE(width_of(shorten_name(bytes, columns, "…")), columns);
        ASSERT_EQ(static_cast<int>(to_ascii(bytes).size()), width_of(bytes));
    }
}

class Locale : public ::testing::Test {
protected:
    void SetUp() override {
        for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
            const char* value = getenv(name);
            saved_.emplace_back(name, value ? std::optional<std::string>(value) : std::nullopt);
            unsetenv(name);
        }
    }
    void TearDown() override {
        for (const auto& [name, value] : saved_) value ? setenv(name, value->c_str(), 1) : unsetenv(name);
    }
    std::vector<std::pair<const char*, std::optional<std::string>>> saved_;
};

TEST_F(Locale, IsJudgedByItsNameIfItIsNotInstalled) {
    EXPECT_FALSE(locale_is_utf8());
    setenv("LANG", "C.UTF-8", 1);
    EXPECT_TRUE(locale_is_utf8());
    setenv("LANG", "xx_YY.UTF-8", 1);
    EXPECT_TRUE(locale_is_utf8());
    setenv("LC_ALL", "xx_YY.ISO-8859-1", 1);
    EXPECT_FALSE(locale_is_utf8());
    setenv("LC_ALL", "C", 1);
    EXPECT_FALSE(locale_is_utf8());
}

}  // namespace
