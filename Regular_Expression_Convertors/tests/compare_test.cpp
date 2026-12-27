#include "regauto/compare.hpp"

#include <gtest/gtest.h>

#include <random>

#include "reference.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"
#include "regauto/match.hpp"
#include "regauto/unicode.hpp"

using namespace regauto;

namespace {
using Side = Comparison::Side;

void expect_difference(const char* first, const char* second, std::u32string_view word, Side side) {
    SCOPED_TRACE(std::string(first) + " and " + second);
    const Comparison result = compare(Pattern(first), Pattern(second));
    EXPECT_FALSE(result);
    EXPECT_EQ(quote_word(result.word), quote_word(word));
    EXPECT_EQ(result.accepted_by, side);
    const Comparison turned = compare(Pattern(second), Pattern(first));
    EXPECT_EQ(turned.word, result.word);
    EXPECT_NE(turned.accepted_by, result.accepted_by);
}
} // namespace

TEST(Compare, KnownPairs) {
    EXPECT_TRUE(compare(Pattern("(p|q)*"), Pattern("(p*q*)*")));
    EXPECT_TRUE(compare(Pattern("p(qp)*"), Pattern("(pq)*p")));
    expect_difference("p*", "p+", U"", Side::first);
    expect_difference("(pq)*", "p*q*", U"p", Side::second);
    expect_difference("(pp)*|(ppp)*", "()|pp+", U"ppppp", Side::second);
}

TEST(Compare, AnyOtherSymbolIsShownByAPrintableOne) {
    expect_difference(".", "p", U"!", Side::first);
    expect_difference(".", "[^\\x00-\\x1F]", std::u32string(1, U'\0'), Side::first);
    expect_difference("[^!-~]", "\\s", U"¡", Side::first);
}

TEST(Compare, EmptyLanguageAndEmptyWordDiffer) {
    expect_difference("[^\\d\\D]", "()", U"", Side::second);
    EXPECT_TRUE(compare(Pattern("[^\\d\\D]"), Pattern("p[^\\d\\D]*[^\\d\\D]")));
}

TEST(Compare, NeedsTheSameAlphabet) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse("pq");
    try {
        compare(Pattern("p"), Pattern("p", options));
        ADD_FAILURE();
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), ErrorKind::alphabet_mismatch);
    }
    // Over a small alphabet two expressions can agree that differ otherwise.
    EXPECT_TRUE(compare(Pattern("[^p]", options), Pattern("q", options)));
    EXPECT_FALSE(compare(Pattern("[^p]"), Pattern("q")));
}

TEST(Compare, WorksOnAutomataOfAnyKind) {
    const Pattern pattern("(p|q)*pq?");
    const Automaton first = to_epsilon_nfa(pattern);
    EXPECT_TRUE(compare(first, remove_epsilon(first)));
    EXPECT_TRUE(compare(minimize(determinize(first)), complete(determinize(first))));
}

TEST(Compare, AgreesWithBruteForceOnRandomPairs) {
    std::mt19937 random(12);
    // Up to a length at which small automata have shown every difference they have. For the letters see reference.hpp;
    // "x" is the representative of the symbols that no expression names, "!" the one the library takes.
    const std::vector<std::u32string> words = reference::all_words(3, 6);
    const auto in_order_of_the_library = [](std::u32string word) {
        for (char32_t& symbol : word)
            if (symbol == U'x') symbol = U'!';
        return word;
    };
    int different = 0;
    for (int round = 0; round < 1500; ++round) {
        const reference::TreePtr trees[] = {reference::random_tree(random, 1 + round % 9),
                                            reference::random_tree(random, 1 + round % 9)};
        const std::string texts[] = {reference::print_standard(*trees[0], &random),
                                     reference::print_standard(*trees[1], &random)};
        SCOPED_TRACE(texts[0] + " and " + texts[1]);
        std::optional<std::u32string> expected;
        for (const std::u32string& word : words) {
            if (expected && word.size() > expected->size()) break;
            if (reference::matches(*trees[0], word) == reference::matches(*trees[1], word)) continue;
            const std::u32string shown = in_order_of_the_library(word);
            if (!expected || shown < *expected) expected = shown;
        }
        const Pattern first(texts[0]);
        const Pattern second(texts[1]);
        const Comparison result = compare(first, second);
        if (!expected) {
            // Either equivalent, or all differences are longer than the words of this test.
            if (!result) { ASSERT_GT(result.word.size(), 6u); }
            continue;
        }
        ++different;
        ASSERT_FALSE(result);
        ASSERT_EQ(quote_word(result.word), quote_word(*expected));
        const bool in_first = static_cast<bool>(match(to_epsilon_nfa(first), result.word));
        const bool in_second = static_cast<bool>(match(to_epsilon_nfa(second), result.word));
        ASSERT_NE(in_first, in_second);
        ASSERT_EQ(result.accepted_by, in_first ? Side::first : Side::second);
    }
    EXPECT_GT(different, 500);
}

TEST(Compare, ExpressionsOfTheSameTreeAreEquivalent) {
    std::mt19937 random(13);
    for (int round = 0; round < 500; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 14);
        const std::string first = reference::print_standard(*tree, &random);
        const std::string second = reference::print_standard(*tree, &random);
        ASSERT_TRUE(compare(Pattern(first), Pattern(second))) << first << " and " << second;
    }
}

// The two minimal DFAs have more than 90,000 states each, and the first word that makes a difference lies behind
// millions of pairs. Most of them follow from others and do not have to be visited.
TEST(Compare, ManyPairsAreNoReasonToGiveUp) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse("pqr");
    const Comparison result = compare(Pattern("[pqr]{0,300}|(([qr]*p){300})*[qr]*", options),
                                      Pattern("[pqr]{0,300}|(([pr]*q){300})*[pr]*", options));
    EXPECT_FALSE(result);
    EXPECT_EQ(result.word, std::u32string(301, U'p'));
    EXPECT_EQ(result.accepted_by, Side::second);
}

TEST(Compare, LongCounterexample) {
    const Comparison result = compare(Pattern("(p{997})*"), Pattern("(p{997}){0,20}"));
    EXPECT_FALSE(result);
    EXPECT_EQ(result.word.size(), 997u * 21u);
    EXPECT_EQ(result.accepted_by, Side::first);
}
