#include "unicode.h"

#include <gtest/gtest.h>

using namespace genx;

TEST(Utf8, RoundTripsEveryScalarValue)
{
    std::string text;
    std::u32string expected;
    for (char32_t c{ 0 }; c <= 0x10FFFF; ++c) {
        if (c == 0xD800)
            c = 0xE000;
        char bytes[4];
        text.append(bytes, encodeUtf8(c, bytes));
        expected.push_back(c);
    }
    const auto decoded{ decodeUtf8(text) };
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(*decoded, expected);
}

TEST(Utf8, MatchesKnownEncodings)
{
    EXPECT_EQ(decodeUtf8("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x94\x92"), U"a\u00E9\u20AC\U0001F512");
    EXPECT_EQ(decodeUtf8(""), U"");
}

TEST(Utf8, RefusesInvalidText)
{
    for (const char *const bad: { "\x80", "\xC0\x80", "\xC1\xBF", "\xC3", "\xC3(", "\xE0\x80\x80", "\xE0\x9F\xBF",
                                  "\xE2\x82", "\xED\xA0\x80", "\xED\xBF\xBF", "\xF0\x80\x80\x80", "\xF0\x8F\xBF\xBF",
                                  "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xF0\x9F\x94", "\xFE", "\xFF", "ab\xFF" })
        EXPECT_FALSE(decodeUtf8(bad).has_value());
}

TEST(Unicode, KnowsWhichCharactersAreSafeInAPassword)
{
    for (char32_t c{ 0x20 }; c < 0x7F; ++c)
        EXPECT_TRUE(isUsableCharacter(c)) << codePointName(c);
    for (const char32_t c: { U'\u00E9', U'\u00DF', U'\u20AC', U'\u0416', U'\u0639', U'\u65E5', U'\uAC00', U'\U0001F512' })
        EXPECT_TRUE(isUsableCharacter(c)) << codePointName(c);
    for (const char32_t c: { U'\0', U'\n', U'\t', char32_t{ 0x7F }, char32_t{ 0x85 }, U'\u00A0', U'\u00AD', U'\u0301',
                             U'\u200B', U'\u200D', U'\u202E', U'\u2028', U'\u3000', U'\uFE0F', U'\uFEFF',
                             char32_t{ 0xFFFE }, char32_t{ 0x1FFFF }, char32_t{ 0xD800 }, char32_t{ 0x110000 },
                             U'\U0001F1E9', U'\U0001F3FD', U'\U000E0100',
                             // Arabic and Hebrew vowel signs, a Devanagari one, and two blank fillers
                             U'\u064E', U'\u0653', U'\u05B8', U'\u093F', U'\u3164', U'\uFFA0' })
        EXPECT_FALSE(isUsableCharacter(c)) << codePointName(c);
}

TEST(Unicode, NamesCodePoints)
{
    EXPECT_EQ(codePointName(U'\u200B'), "U+200B");
    EXPECT_EQ(codePointName(U'\t'), "U+0009");
    EXPECT_EQ(codePointName(U'\U0001F1E9'), "U+1F1E9");
}
