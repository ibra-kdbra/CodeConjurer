#include "regauto/pattern.hpp"

#include <gtest/gtest.h>

#include <random>

#include "regauto/convert.hpp"
#include "regauto/error.hpp"
#include "regauto/match.hpp"
#include "regauto/unicode.hpp"

using namespace regauto;

namespace {

ParseOptions standard(const std::string& alphabet = "") {
    ParseOptions options;
    if (!alphabet.empty()) options.alphabet = SymbolSet::parse(alphabet);
    return options;
}

ParseOptions textbook() {
    ParseOptions options;
    options.syntax = Syntax::textbook;
    return options;
}

struct Malformed {
    const char* text;
    std::size_t position;
    ErrorKind kind;
};

void expect_error(const Malformed& expected, const ParseOptions& options) {
    SCOPED_TRACE(expected.text);
    try {
        Pattern pattern(expected.text, options);
        ADD_FAILURE() << "accepted";
    } catch (const Error& error) {
        EXPECT_EQ(static_cast<int>(error.kind()), static_cast<int>(expected.kind)) << error.what();
        ASSERT_TRUE(error.position());
        EXPECT_EQ(error.position()->character, expected.position) << error.what();
        // The byte offset names the same place.
        const std::u32string symbols = decode_utf8(expected.text);
        EXPECT_EQ(error.position()->byte, encode_utf8(symbols.substr(0, expected.position - 1)).size());
    }
}

bool accepts(const std::string& expression, std::string_view word, const ParseOptions& options = {}) {
    return static_cast<bool>(match(to_epsilon_nfa(Pattern(expression, options)), word));
}

} // namespace

class MalformedStandard : public testing::TestWithParam<Malformed> {};
TEST_P(MalformedStandard, IsReportedAtItsPosition) { expect_error(GetParam(), {}); }
INSTANTIATE_TEST_SUITE_P(
    Pattern, MalformedStandard,
    testing::Values(
        Malformed{"(pq", 1, ErrorKind::unclosed_group}, Malformed{"pq)r", 3, ErrorKind::unopened_group},
        Malformed{"*p", 1, ErrorKind::nothing_to_repeat}, Malformed{"p|*q", 3, ErrorKind::nothing_to_repeat},
        Malformed{"p|", 3, ErrorKind::empty_alternative}, Malformed{"p{4,2}", 2, ErrorKind::reversed_repetition},
        Malformed{"p{2", 2, ErrorKind::unclosed_repetition}, Malformed{"[z-a]", 2, ErrorKind::reversed_range},
        Malformed{"pq\\", 3, ErrorKind::trailing_backslash},
        // the rest of the rules
        Malformed{"", 1, ErrorKind::empty_expression}, Malformed{"|p", 1, ErrorKind::empty_alternative},
        Malformed{"p||q", 3, ErrorKind::empty_alternative}, Malformed{"(p|)", 4, ErrorKind::empty_alternative},
        Malformed{"(|p)", 2, ErrorKind::empty_alternative}, Malformed{"(", 1, ErrorKind::unclosed_group},
        Malformed{"*", 1, ErrorKind::nothing_to_repeat}, Malformed{")", 1, ErrorKind::unopened_group},
        Malformed{"(+p)", 2, ErrorKind::nothing_to_repeat}, Malformed{"?", 1, ErrorKind::nothing_to_repeat},
        Malformed{"{2}", 1, ErrorKind::nothing_to_repeat}, Malformed{"(p(q)", 1, ErrorKind::unclosed_group},
        Malformed{"^p", 1, ErrorKind::needs_escape}, Malformed{"p$", 2, ErrorKind::needs_escape},
        Malformed{"p]", 2, ErrorKind::needs_escape}, Malformed{"p}", 2, ErrorKind::needs_escape},
        Malformed{"p{,3}", 2, ErrorKind::bad_repetition}, Malformed{"p{}", 3, ErrorKind::bad_repetition},
        Malformed{"p{x}", 3, ErrorKind::bad_repetition}, Malformed{"p{2x}", 4, ErrorKind::bad_repetition},
        Malformed{"p{2,x}", 5, ErrorKind::bad_repetition}, Malformed{"p{2, 3}", 5, ErrorKind::bad_repetition},
        Malformed{"p{", 2, ErrorKind::unclosed_repetition}, Malformed{"p{2,", 2, ErrorKind::unclosed_repetition},
        Malformed{"p{2,3", 2, ErrorKind::unclosed_repetition}, Malformed{"q[p", 2, ErrorKind::unclosed_class},
        Malformed{"[", 1, ErrorKind::unclosed_class}, Malformed{"[^", 1, ErrorKind::unclosed_class},
        Malformed{"[p-", 1, ErrorKind::unclosed_class}, Malformed{"[]", 1, ErrorKind::empty_class},
        Malformed{"[^]", 1, ErrorKind::empty_class}, Malformed{"[p-\\d]", 4, ErrorKind::bad_range},
        Malformed{"[\\d-p]", 2, ErrorKind::bad_range}, Malformed{"[a-c-e]", 5, ErrorKind::needs_escape},
        Malformed{"[p[]", 3, ErrorKind::needs_escape}, Malformed{"p\\q", 2, ErrorKind::unknown_escape},
        Malformed{"[\\q]", 2, ErrorKind::unknown_escape}, Malformed{"\\x4", 1, ErrorKind::bad_code_point},
        Malformed{"\\xg0", 1, ErrorKind::bad_code_point}, Malformed{"\\u41", 1, ErrorKind::bad_code_point},
        Malformed{"\\u{}", 1, ErrorKind::bad_code_point}, Malformed{"\\u{41", 1, ErrorKind::bad_code_point},
        Malformed{"\\u{110000}", 1, ErrorKind::bad_code_point}, Malformed{"\\u{D800}", 1, ErrorKind::bad_code_point},
        Malformed{"\\u{FFFFFFFFFFFFFFFFFFFF}", 1, ErrorKind::bad_code_point},
        // positions count characters, not bytes
        Malformed{"äöü)", 4, ErrorKind::unopened_group}, Malformed{"日本|", 4, ErrorKind::empty_alternative},
        // counts beyond the limit, also beyond every integer type
        Malformed{"p{10001}", 3, ErrorKind::repetition_limit},
        Malformed{"p{1,4294967296}", 5, ErrorKind::repetition_limit},
        Malformed{"p{99999999999999999999999999999999}", 3, ErrorKind::repetition_limit},
        // 2^32 + 3 and 2^64 + 3, which must not come round to 3
        Malformed{"p{4294967299}", 3, ErrorKind::repetition_limit},
        Malformed{"p{18446744073709551619}", 3, ErrorKind::repetition_limit}));

class MalformedTextbook : public testing::TestWithParam<Malformed> {};
TEST_P(MalformedTextbook, IsReportedAtItsPosition) { expect_error(GetParam(), textbook()); }
INSTANTIATE_TEST_SUITE_P(
    Pattern, MalformedTextbook,
    testing::Values(Malformed{"a.", 3, ErrorKind::nothing_to_join}, Malformed{".a", 1, ErrorKind::nothing_to_join},
                    Malformed{"a..b", 3, ErrorKind::nothing_to_join}, Malformed{"a.|b", 3, ErrorKind::nothing_to_join},
                    Malformed{"a.*", 3, ErrorKind::nothing_to_repeat}, Malformed{"(a.)", 4, ErrorKind::nothing_to_join},
                    Malformed{"a+", 3, ErrorKind::empty_alternative}, Malformed{"+a", 1, ErrorKind::empty_alternative},
                    Malformed{"a?", 2, ErrorKind::needs_escape}, Malformed{"a b", 2, ErrorKind::needs_escape},
                    Malformed{"[ab]", 1, ErrorKind::needs_escape}, Malformed{"a{2}", 2, ErrorKind::needs_escape},
                    Malformed{"\\d", 1, ErrorKind::unknown_escape}, Malformed{"*", 1, ErrorKind::nothing_to_repeat},
                    Malformed{"(a", 1, ErrorKind::unclosed_group}, Malformed{"a)", 2, ErrorKind::unopened_group},
                    Malformed{"", 1, ErrorKind::empty_expression},
                    // signs beyond ASCII are no letters either, whether they look like an operator or like nothing
                    Malformed{"a·b", 2, ErrorKind::needs_escape}, Malformed{"a∪b", 2, ErrorKind::needs_escape},
                    Malformed{"é€", 2, ErrorKind::needs_escape}, Malformed{"a\u00A0b", 2, ErrorKind::needs_escape},
                    Malformed{"a\u200Bb", 2, ErrorKind::needs_escape}));

TEST(Pattern, SymbolsOutsideTheAlphabetAreErrors) {
    expect_error({"pqr", 3, ErrorKind::outside_alphabet}, standard("pq"));
    expect_error({"[pr]", 3, ErrorKind::outside_alphabet}, standard("pq"));
    expect_error({"[^r]", 3, ErrorKind::outside_alphabet}, standard("pq"));
    expect_error({"p[p-r]", 5, ErrorKind::outside_alphabet}, standard("pq"));
    expect_error({"p[p-r]", 3, ErrorKind::outside_alphabet}, standard("pr")); // the q in between is missing
    expect_error({"p\\n", 2, ErrorKind::outside_alphabet}, standard("pq"));
    EXPECT_NO_THROW(Pattern("[p-q].\\w\\d", standard("pq"))); // class escapes take what the alphabet has
}

TEST(Pattern, NeedsAnAlphabet) {
    ParseOptions options;
    options.alphabet = SymbolSet();
    EXPECT_THROW(Pattern("p", options), Error);
}

TEST(Pattern, InvalidUtf8IsReportedWithByteOffset) {
    try {
        Pattern pattern("ä\xFF");
        ADD_FAILURE();
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), ErrorKind::invalid_utf8);
        EXPECT_EQ(error.position()->byte, 2u);
        EXPECT_EQ(error.position()->character, 2u);
    }
}

TEST(Pattern, HintsNameTheRemedy) {
    const auto hint = [](const char* text) -> std::string {
        try {
            Pattern pattern(text);
        } catch (const Error& error) {
            return error.hint();
        }
        return "no error";
    };
    EXPECT_NE(hint("p{,3}").find("{0,n}"), std::string::npos);
    EXPECT_NE(hint("p|").find("()"), std::string::npos);
    EXPECT_NE(hint("").find("()"), std::string::npos);
    EXPECT_NE(hint("^p").find("\\^"), std::string::npos);
    EXPECT_NE(hint("p$").find("\\$"), std::string::npos);
}

TEST(Pattern, TheMarkerStandsBelowTheProblem) {
    const auto shown = [](const std::string& text) -> std::string {
        try {
            Pattern pattern(text);
        } catch (const Error& error) {
            std::string message = describe(error, text);
            return message.substr(message.find('\n') + 1, message.find("^\n") - message.find('\n'));
        }
        return "";
    };
    EXPECT_EQ(shown("p|*q"), "  p|*q\n    ^");
    EXPECT_EQ(shown("äö)"), "  äö)\n    ^");
    EXPECT_EQ(shown("日本)"), "  日本)\n      ^");
    EXPECT_EQ(shown("\tp)"), "  \\tp)\n     ^");
    EXPECT_EQ(shown("a b)"), "  a b)\n     ^");
    EXPECT_EQ(shown("p|"), "  p|\n    ^");
    EXPECT_EQ(shown("ก\u0E47)"), "  ก\\u{E47})\n          ^"); // the vowel sign would not take a column
    EXPECT_EQ(shown(std::string(100, 'p') + ")" + std::string(100, 'q')),
              "  ..." + std::string(30, 'p') + ")" + std::string(30, 'q') + "...\n" + std::string(35, ' ') + "^");
}

TEST(Pattern, PrecedenceFromWeakToStrong) {
    // union, concatenation, repetition
    EXPECT_TRUE(accepts("pq|r", "pq"));
    EXPECT_TRUE(accepts("pq|r", "r"));
    EXPECT_FALSE(accepts("pq|r", "pr"));
    EXPECT_TRUE(accepts("pq*", "pqq"));
    EXPECT_FALSE(accepts("pq*", "pqpq"));
    EXPECT_TRUE(accepts("(pq)*", "pqpq"));
    EXPECT_TRUE(accepts("p|q*", "qq"));
    EXPECT_FALSE(accepts("p|q*", "pp"));
}

TEST(Pattern, SeveralPostfixOperatorsApplyOneAfterTheOther) {
    for (const char* word : {"", "p", "ppp"}) EXPECT_TRUE(accepts("p+?", word)) << word;
    EXPECT_TRUE(accepts("p{2}*", ""));
    EXPECT_TRUE(accepts("p{2}*", "pppp"));
    EXPECT_FALSE(accepts("p{2}*", "ppp"));
}

TEST(Pattern, EveryUnspecialCharacterIsASymbol) {
    for (const char* word : {"a1b", "a b", "50%", "a,b;c", "\"quoted\"", "/usr/bin", "äß語", "e", "-", "a\nb"})
        EXPECT_TRUE(accepts(word, word)) << word;
    EXPECT_FALSE(accepts("a b", "a"));
    EXPECT_FALSE(accepts("e", ""));
}

TEST(Pattern, EscapesGiveTheirSymbol) {
    for (char c : std::string("|*+?{}()[].\\^$-"))
        EXPECT_TRUE(accepts(std::string("\\") + c, std::string(1, c))) << c;
    EXPECT_TRUE(accepts("\\ε", "ε"));
    EXPECT_TRUE(accepts("ε", ""));
    EXPECT_TRUE(accepts("\\n\\t\\r\\f\\v", "\n\t\r\f\v"));
    EXPECT_TRUE(accepts("\\x41\\u{3B1}\\u{1F600}\\u{000042}", "Aα😀B"));
    EXPECT_TRUE(accepts("\\x00", std::string_view("\0", 1)));
}

TEST(Pattern, Classes) {
    EXPECT_TRUE(accepts("[a-c-]", "-"));
    EXPECT_TRUE(accepts("[-a]", "-"));
    EXPECT_TRUE(accepts("[a^]", "^"));
    EXPECT_FALSE(accepts("[a^]", "b"));
    EXPECT_TRUE(accepts("[^^]", "b"));
    EXPECT_FALSE(accepts("[^^]", "^"));
    EXPECT_TRUE(accepts("[.*|$ε()]", "ε"));
    EXPECT_TRUE(accepts("[.*|$ε()]", "*"));
    EXPECT_FALSE(accepts("[.]", "a"));
    EXPECT_TRUE(accepts("[\\]\\[\\-\\\\]", "]"));
    EXPECT_TRUE(accepts("[+--]", ","));
    EXPECT_TRUE(accepts("[\\x41-\\x43]", "B"));
    EXPECT_TRUE(accepts("[\\d_]", "7"));
    EXPECT_TRUE(accepts("[\\Dx]", "a"));
    EXPECT_FALSE(accepts("[^\\d]", "7"));
    EXPECT_TRUE(accepts("[а-я]", "ж"));
}

TEST(Pattern, ClassEscapes) {
    const std::string letters = "aZ_5 \t\n\v\f\r-é";
    const auto members = [&](const std::string& escape) {
        std::string result;
        for (char32_t symbol : decode_utf8(letters)) {
            const std::string word = encode_utf8({&symbol, 1});
            if (accepts(escape, word)) result += word;
        }
        return result;
    };
    EXPECT_EQ(members("\\d"), "5");
    EXPECT_EQ(members("\\w"), "aZ_5");
    EXPECT_EQ(members("\\s"), " \t\n\v\f\r");
    EXPECT_EQ(members("\\D"), "aZ_ \t\n\v\f\r-é");
    EXPECT_EQ(members("\\W"), " \t\n\v\f\r-é");
    EXPECT_EQ(members("\\S"), "aZ_5-é");
    EXPECT_EQ(members("."), letters);
}

TEST(Pattern, TextbookNotation) {
    const ParseOptions options = textbook();
    EXPECT_TRUE(accepts("a+b", "b", options));
    EXPECT_FALSE(accepts("a+b", "aab", options));
    EXPECT_TRUE(accepts("a|b", "a", options));
    EXPECT_TRUE(accepts("a.b", "ab", options));
    EXPECT_FALSE(accepts("a.b", "axb", options));
    EXPECT_TRUE(accepts("a.b*.(c+d)", "abbd", options));
    for (const char* empty : {"$", "ε", "()"}) {
        EXPECT_TRUE(accepts(empty, "", options)) << empty;
        EXPECT_TRUE(accepts(std::string(empty) + "+a", "a", options)) << empty;
    }
    EXPECT_TRUE(accepts("a1", "a1", options));
    EXPECT_TRUE(accepts("e", "e", options)); // an ordinary letter
    EXPECT_TRUE(accepts("\\+\\.\\ \\-\\$", "+. -$", options));
    EXPECT_TRUE(accepts("é", "é", options));
    EXPECT_TRUE(accepts("α+ж", "ж", options));
    EXPECT_TRUE(accepts("e\u0301.a", "e\u0301a", options)); // a letter with a mark of its own
    EXPECT_TRUE(accepts("a\\∪b", "a∪b", options));
}

TEST(Pattern, NodesDescribeTheExpression) {
    const Pattern pattern("p{2,5}|qr");
    ASSERT_EQ(pattern.root().kind, Pattern::Kind::alternation);
    const Pattern::Node& repetition = pattern.nodes()[pattern.root().first_child];
    EXPECT_EQ(repetition.kind, Pattern::Kind::repetition);
    EXPECT_EQ(repetition.min, 2u);
    EXPECT_EQ(repetition.max, 5u);
    const Pattern::Node& sequence = pattern.nodes()[repetition.next_sibling];
    EXPECT_EQ(sequence.kind, Pattern::Kind::concatenation);
    EXPECT_EQ(sequence.next_sibling, Pattern::none);
    for (std::size_t i = 0; i < pattern.nodes().size(); ++i)
        if (pattern.nodes()[i].first_child != Pattern::none) { EXPECT_LT(pattern.nodes()[i].first_child, i); }
}

// Whatever comes in, the answer is a pattern or an Error with a position inside the text.
TEST(Pattern, RandomTextNeverDoesHarm) {
    std::mt19937 random(3);
    const std::string pieces[] = {"p", "q", "|", "*", "+", "?", "{", "}", "(", ")", "[", "]", "-", "^", "$", ".", "\\",
                                  ",", "1", "3", "ε", "\\d", "\\x4", "\\u{", "語", " ", "\n", "\xC3", "\xFF"};
    ParseOptions restricted[] = {standard(), textbook(), standard("p-q1ε")};
    int accepted = 0;
    for (int round = 0; round < 60000; ++round) {
        std::string text;
        for (unsigned i = random() % 12; i > 0; --i) {
            if (random() % 20 == 0)
                text += static_cast<char>(random());
            else
                text += pieces[random() % std::size(pieces)];
        }
        try {
            const Pattern pattern(text, restricted[round % 3]);
            Limits limits;
            limits.max_states = 500;
            const Automaton automaton = to_epsilon_nfa(pattern, limits);
            match(automaton, std::u32string_view(U"pq"));
            ++accepted;
        } catch (const Error& error) {
            if (!error.position()) {
                ASSERT_TRUE(is_limit(error.kind()));
                continue;
            }
            ASSERT_GE(error.position()->character, 1u);
            ASSERT_LE(error.position()->character, text.size() + 1);
            ASSERT_LE(error.position()->byte, text.size());
            ASSERT_FALSE(describe(error, text).empty());
        }
    }
    EXPECT_GT(accepted, 1000); // the texts are not all rejected at the first character
}
