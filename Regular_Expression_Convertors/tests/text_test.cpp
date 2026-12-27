#include <gtest/gtest.h>

#include <random>
#include <set>

#include "regauto/error.hpp"
#include "regauto/symbol_set.hpp"
#include "regauto/unicode.hpp"

using namespace regauto;

TEST(Utf8, RoundTripAtTheEdgesOfEveryLength) {
    const std::u32string symbols = {0, 0x7F, 0x80, 0x7FF, 0x800, 0xD7FF, 0xE000, 0xFFFF, 0x10000, 0x10FFFF};
    EXPECT_EQ(decode_utf8(encode_utf8(symbols)), symbols);
    EXPECT_EQ(encode_utf8(U"aé€😀"), "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
}

TEST(Utf8, InvalidBytesAreReportedWithTheirOffset) {
    const std::string bad[] = {
        "\x80",             // continuation without a beginning
        "\xC0\xAF",         // overlong
        "\xE0\x80\xAF",     // overlong
        "\xF0\x80\x80\xAF", // overlong
        "\xED\xA0\x80",     // surrogate
        "\xF4\x90\x80\x80", // above U+10FFFF
        "\xFF",
        "\xE2\x82",         // cut off
        "\xE2\x28\xA1",
    };
    for (const std::string& bytes : bad) {
        const std::string text = "é" + bytes;
        try {
            decode_utf8(text);
            ADD_FAILURE() << "accepted";
        } catch (const Error& error) {
            EXPECT_EQ(error.kind(), ErrorKind::invalid_utf8);
            ASSERT_TRUE(error.position());
            EXPECT_EQ(error.position()->byte, 2u);
            EXPECT_EQ(error.position()->character, 2u);
            EXPECT_NE(describe(error, text).find("byte offset 2"), std::string::npos);
        }
    }
}

TEST(Unicode, WhatCannotBeSeenIsEscaped) {
    EXPECT_EQ(escape_symbol(U'p'), "p");
    EXPECT_EQ(escape_symbol(U'ß'), "ß");
    EXPECT_EQ(escape_symbol(U'語'), "語");
    EXPECT_EQ(escape_symbol(U' '), "\\x20");
    EXPECT_EQ(escape_symbol(U'\n'), "\\n");
    EXPECT_EQ(escape_symbol(U'\v'), "\\v");
    EXPECT_EQ(escape_symbol(0), "\\x00");
    EXPECT_EQ(escape_symbol(0x1F), "\\x1F");
    EXPECT_EQ(escape_symbol(0x301), "\\u{301}");   // combining accent
    EXPECT_EQ(escape_symbol(0x202E), "\\u{202E}"); // right-to-left override
    EXPECT_EQ(escape_symbol(0x10FFFF), "\\u{10FFFF}");
}

TEST(Unicode, MarksOfAllScriptsAreEscaped) {
    // They are drawn on the symbol in front of them and would move everything behind them.
    for (char32_t mark : {0x05BF, 0x0670, 0x0941, 0x0E38, 0x0E47, 0x20D0, 0x1D167, 0xE0100})
        EXPECT_FALSE(is_printable(mark)) << escape_symbol(mark);
    for (char32_t blank : {0x00A0, 0x200B, 0x2028, 0x3000, 0xFEFF, 0xE000, 0xFFFF})
        EXPECT_FALSE(is_printable(blank)) << escape_symbol(blank);
    for (char32_t symbol : {U'ก', U'क', U'א', U'あ', U'😀', U'€', U'·'})
        EXPECT_TRUE(is_printable(symbol)) << escape_symbol(symbol);
}

TEST(Unicode, LettersAndDigitsOfAllScripts) {
    for (char32_t symbol : {U'a', U'Z', U'0', U'é', U'ß', U'α', U'ж', U'語', U'ก', U'٣', char32_t{0x301}, char32_t{0xE38}})
        EXPECT_TRUE(is_letter_or_digit(symbol)) << escape_symbol(symbol);
    for (char32_t symbol : {U'_', U'-', U' ', U'@', U'[', U'`', U'{', U'·', U'×', U'÷', U'∪', U'€', U'“', U'😀',
                            char32_t{0xA0}, char32_t{0x200B}, char32_t{0x10FFFF}})
        EXPECT_FALSE(is_letter_or_digit(symbol)) << escape_symbol(symbol);
}

TEST(Unicode, WordsAreQuotedAndTheEmptyWordIsNot) {
    EXPECT_EQ(quote_word(U""), "ε");
    EXPECT_EQ(quote_word(U"ε"), "\"ε\"");
    EXPECT_EQ(quote_word(U"a b\t\"\\"), "\"a b\\t\\\"\\\\\"");
}

TEST(Unicode, WideSymbolsTakeTwoColumns) {
    EXPECT_EQ(display_width("abc"), 3u);
    EXPECT_EQ(display_width("日本"), 4u);
    EXPECT_EQ(display_width("é"), 1u);
}

TEST(SymbolSet, KeepsSortedRangesWithoutSurrogates) {
    const SymbolSet set({{U'm', U'p'}, {U'a', U'c'}, {U'd', U'f'}, {U'z', U'y'}, {U'n', U'x'}});
    EXPECT_EQ(set.ranges(), (std::vector<SymbolRange>{{U'a', U'f'}, {U'm', U'x'}}));
    EXPECT_EQ(set.size(), 18u);
    EXPECT_EQ(SymbolSet::all().size(), 0x110000u - 0x800u);
    EXPECT_FALSE(SymbolSet::all().contains(0xD800));
    EXPECT_TRUE(SymbolSet({{0xD800, 0xDFFF}}).empty());
    EXPECT_EQ(SymbolSet({{0xD000, 0xE000}}).size(), 0x801u);
}

TEST(SymbolSet, OperationsAgreeWithStdSet) {
    std::mt19937 random(1);
    for (int round = 0; round < 500; ++round) {
        std::set<char32_t> plain[2];
        std::vector<SymbolRange> ranges[2];
        for (int side = 0; side < 2; ++side)
            for (unsigned i = random() % 5; i > 0; --i) {
                const char32_t first = random() % 40;
                const char32_t last = first + random() % 8;
                ranges[side].push_back({first, last});
                for (char32_t symbol = first; symbol <= last; ++symbol) plain[side].insert(symbol);
            }
        const SymbolSet a(ranges[0]);
        const SymbolSet b(ranges[1]);
        const SymbolSet both = a | b;
        const SymbolSet common = a & b;
        const SymbolSet only_a = a - b;
        bool b_inside_a = true;
        for (char32_t symbol = 0; symbol < 50; ++symbol) {
            const bool in_a = plain[0].count(symbol) != 0;
            const bool in_b = plain[1].count(symbol) != 0;
            ASSERT_EQ(a.contains(symbol), in_a);
            ASSERT_EQ(both.contains(symbol), in_a || in_b);
            ASSERT_EQ(common.contains(symbol), in_a && in_b);
            ASSERT_EQ(only_a.contains(symbol), in_a && !in_b);
            b_inside_a = b_inside_a && (in_a || !in_b);
        }
        ASSERT_EQ(a.contains(b), b_inside_a);
        ASSERT_EQ(a.size(), plain[0].size());
        ASSERT_EQ(only_a | common, a);
    }
}

TEST(SymbolSet, IsReadFromTheNotationOfClasses) {
    EXPECT_EQ(SymbolSet::parse("pq"), SymbolSet({{U'p', U'q'}}));
    EXPECT_EQ(SymbolSet::parse("a-c0-9"), SymbolSet({{U'0', U'9'}, {U'a', U'c'}}));
    EXPECT_EQ(SymbolSet::parse("-a]["), SymbolSet({{U'-', U'-'}, {U'[', U'['}, {U']', U']'}, {U'a', U'a'}}));
    EXPECT_EQ(SymbolSet::parse("a-"), SymbolSet({{U'-', U'-'}, {U'a', U'a'}}));
    EXPECT_EQ(SymbolSet::parse("^\\d\\n"), SymbolSet({{U'0', U'9'}, {U'\n', U'\n'}, {U'^', U'^'}}));
    EXPECT_TRUE(SymbolSet::parse("").empty());
    EXPECT_THROW(SymbolSet::parse("z-a"), Error);
    EXPECT_THROW(SymbolSet::parse("a\\"), Error);
}

TEST(SymbolSet, TextReadsLikeAnExpression) {
    EXPECT_EQ(to_string(SymbolSet(U'p')), "p");
    EXPECT_EQ(to_string(SymbolSet(U'*')), "*");
    EXPECT_EQ(to_string(SymbolSet(U'ε')), "\\ε");
    EXPECT_EQ(to_string(SymbolSet(U' ')), "\\x20");
    EXPECT_EQ(to_string(SymbolSet::parse("a-cx-y")), "[a-cxy]");
    EXPECT_EQ(to_string(SymbolSet::parse("\\]\\-\\^")), "[\\-\\]\\^]");
}
