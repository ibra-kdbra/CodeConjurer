#include "name_pattern.h"

#include <gtest/gtest.h>

#include <random>
#include <regex>

namespace abidump {
namespace {

using Syntax = NamePattern::Syntax;
using Result = NamePattern::Result;

bool found(const std::string& pattern, const std::string& name, bool ignore_case = false) {
    const Result result = NamePattern(pattern, Syntax::regular_expression, ignore_case).search(name);
    EXPECT_NE(result, Result::gave_up) << pattern;
    return result == Result::yes;
}

std::string error_of(const std::string& pattern) {
    try {
        NamePattern(pattern, Syntax::regular_expression, false);
    } catch (const PatternError& error) {
        return error.what();
    }
    return "";
}

TEST(NamePattern, FoundAnywhere) {
    EXPECT_TRUE(found("open", "Car::open(int, bool)"));
    EXPECT_TRUE(found("^Car::.*\\(int", "Car::open(int, bool)"));
    EXPECT_FALSE(found("^open", "Car::open(int, bool)"));
    EXPECT_TRUE(found("bool\\)$", "Car::open(int, bool)"));
    EXPECT_TRUE(found("", "anything"));
    EXPECT_TRUE(found("", ""));
    EXPECT_FALSE(found("a", ""));
}

TEST(NamePattern, Alternatives) {
    for (const char* name : {"Car", "Boat"}) EXPECT_TRUE(found("^(Car|Boat)$", name));
    EXPECT_FALSE(found("^(Car|Boat)$", "Carboat"));
    EXPECT_TRUE(found("x|", "abc")) << "an empty alternative matches everywhere";
}

TEST(NamePattern, ElementsOfTheSyntax) {
    EXPECT_TRUE(found("a.c", "abc"));
    EXPECT_FALSE(found("a.c", "a\nc"));
    EXPECT_TRUE(found("[a-c]x", "bx"));
    EXPECT_FALSE(found("[^a-c]x", "bx"));
    EXPECT_FALSE(found("[]", "x")) << "in this syntax it is a set without characters";
    EXPECT_TRUE(found("[^]", "\n"));
    EXPECT_TRUE(found("[[:digit:]]{2}", "x42"));
    EXPECT_FALSE(found("[[:upper:]]", "abc"));
    EXPECT_TRUE(found("\\d+\\.\\d+", "v10.25"));
    EXPECT_TRUE(found("\\bopen\\b", "Car::open()"));
    EXPECT_FALSE(found("\\bpen\\b", "Car::open()"));
    EXPECT_TRUE(found("o\\Bp", "open"));
    EXPECT_TRUE(found("\\x43\\u0061r", "Car"));
    EXPECT_TRUE(found("(a)(b)\\2\\1", "abba"));
    EXPECT_FALSE(found("(a)(b)\\2\\1", "abab"));
    EXPECT_TRUE(found("Car(?=::)", "Car::open"));
    EXPECT_FALSE(found("Car(?!::)", "Car::open"));
    EXPECT_TRUE(found("(?:ab){2}", "abab"));
    EXPECT_FALSE(found("^(?:ab){3,}$", "abab"));
    EXPECT_TRUE(found("^a{2,3}?$", "aaa"));
    EXPECT_TRUE(found("operator\\+=", "operator+="));
    EXPECT_TRUE(found("\\$x", "$x"));
}

TEST(NamePattern, CaseOnlyWhenAsked) {
    EXPECT_FALSE(found("CAR", "Car"));
    EXPECT_TRUE(found("CAR", "Car", true));
    EXPECT_TRUE(found("[a-z]{3}", "CAR", true));
    EXPECT_TRUE(found("(c)a\\1", "CaC", true));
    EXPECT_FALSE(found("\xc3\x84", "\xc3\xa4", true)) << "only the letters of ASCII";
}

TEST(NamePattern, PlainTextHasNoSpecialCharacters) {
    const NamePattern pattern("a.b[(", Syntax::plain_text, false);
    EXPECT_EQ(pattern.search("xa.b[(y"), Result::yes);
    EXPECT_EQ(pattern.search("xaab[(y"), Result::no);
    EXPECT_EQ(NamePattern("CAR", Syntax::plain_text, true).search("a Car"), Result::yes);
    EXPECT_EQ(NamePattern("CAR", Syntax::plain_text, false).search("a Car"), Result::no);
    EXPECT_TRUE(NamePattern("", Syntax::plain_text, false).matches_everything());
}

TEST(NamePattern, ErrorsNameTheReasonAndThePlace) {
    for (const char* pattern : {"[abc", "(", ")", "a)", "(a", "*a", "a**", "a{2", "a{3,2}", "\\", "[z-a]", "(?<a>b)", "\\1", "[[:nothing:]]",
                                "a{99999999999}", "\\u12", "(?", "+", "?"}) {
        const std::string message = error_of(pattern);
        EXPECT_FALSE(message.empty()) << pattern << " was accepted";
        EXPECT_NE(message.find("character"), std::string::npos) << pattern << ": " << message;
    }
    EXPECT_NE(error_of("abc[def").find("4"), std::string::npos) << error_of("abc[def");
}

TEST(NamePattern, SameAnswersAsTheStandardLibrary) {
    const std::string pieces[] = {"a", "b", "c", ".", "[ab]", "[^a]", "(a|b)", "(?:bc)", "\\w", "\\b", "a*", "b+", "c?", "(ab)*", "a{1,2}", "^", "$", "|"};
    std::mt19937 random(2024);
    const auto pick = [&](std::size_t count) { return static_cast<std::size_t>(random() % count); };
    int compared = 0, matches = 0;
    for (int i = 0; i < 4000; ++i) {
        std::string pattern;
        for (std::size_t n = 1 + pick(5); n > 0; --n) pattern += pieces[pick(std::size(pieces))];
        std::regex reference;
        try {
            reference = std::regex(pattern);
        } catch (const std::regex_error&) {
            continue;
        }
        const NamePattern mine(pattern, Syntax::regular_expression, false);
        for (int k = 0; k < 5; ++k) {
            std::string name;
            for (std::size_t n = pick(8); n > 0; --n) name += "abcd"[pick(4)];
            const bool expected = std::regex_search(name, reference);
            ASSERT_EQ(mine.search(name) == Result::yes, expected) << pattern << " in " << name;
            ++compared;
            matches += expected;
        }
    }
    EXPECT_GT(compared, 10000);
    EXPECT_GT(matches, 1000);
    EXPECT_LT(matches, compared - 1000);
}

TEST(NamePattern, LongNamesAndExpressionsNeedNoStack) {
    const std::string name(1000000, 'a');
    EXPECT_TRUE(found("(a|b)*$", name));
    EXPECT_FALSE(found("^(a|b)*c$", name));
    EXPECT_FALSE(found("(a*)*c", name)) << "an expression that takes exponential time in simple programs";
    std::string deep;
    for (int i = 0; i < 100000; ++i) deep += "(?:";
    deep += "a";
    for (int i = 0; i < 100000; ++i) deep += ")";
    EXPECT_TRUE(found(deep, "bab"));
    std::string wide = "x";
    for (int i = 0; i < 50000; ++i) wide += "|y" + std::to_string(i);
    EXPECT_TRUE(found("^(" + wide + ")$", "y49999"));
    EXPECT_FALSE(found("^(" + wide + ")$", "y50000"));
}

TEST(NamePattern, RepetitionsCannotFillTheMemory) {
    const std::string message = error_of("((((a{1000}){1000}){1000}){1000}){1000}");
    EXPECT_NE(message, "") << "the expression stands for 10^15 characters";
}

TEST(NamePattern, ReferencesGiveUpInsteadOfHanging) {
    const NamePattern pattern("^(a*)(a*)(a*)(a*)(a*)(a*)\\1\\2\\3\\4\\5\\6b$", Syntax::regular_expression, false);
    EXPECT_EQ(pattern.search(std::string(3000, 'a')), Result::gave_up);
    EXPECT_EQ(pattern.search("aab"), Result::yes) << "the object can still be used";
}

}  // namespace
}  // namespace abidump
