#include <gtest/gtest.h>

#include <random>
#include <regex>

#include "reference.hpp"
#include "regauto/convert.hpp"
#include "regauto/match.hpp"
#include "regauto/unicode.hpp"

using namespace regauto;

namespace {

/// All four automata against the matcher that works on the tree.
void expect_agreement(const reference::Tree& tree, const std::string& text, const ParseOptions& options,
                      const std::vector<std::u32string>& words) {
    SCOPED_TRACE(text);
    const Pattern pattern(text, options);
    const Automaton automata[] = {convert(pattern, AutomatonKind::epsilon_nfa), convert(pattern, AutomatonKind::nfa),
                                  convert(pattern, AutomatonKind::dfa), convert(pattern, AutomatonKind::minimal_dfa)};
    for (const std::u32string& word : words) {
        const bool expected = reference::matches(tree, word);
        for (const Automaton& automaton : automata)
            ASSERT_EQ(static_cast<bool>(match(automaton, word)), expected)
                << quote_word(word) << " with the " << name(automaton.kind());
        ASSERT_EQ(static_cast<bool>(match(complete(automata[2]), word)), expected);
    }
}

} // namespace

TEST(Agreement, StandardNotationOverUnicode) {
    std::mt19937 random(8);
    const std::vector<std::u32string> words = reference::all_words(3, 4);
    for (int round = 0; round < 2500; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 16);
        expect_agreement(*tree, reference::print_standard(*tree, &random), {}, words);
    }
}

TEST(Agreement, StandardNotationOverARestrictedAlphabet) {
    std::mt19937 random(9);
    const std::vector<std::u32string> words = reference::all_words(2, 6);
    ParseOptions options;
    options.alphabet = SymbolSet::parse("pq");
    for (int round = 0; round < 1500; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 16);
        expect_agreement(*tree, reference::print_standard(*tree, &random), options, words);
    }
}

TEST(Agreement, TextbookNotation) {
    std::mt19937 random(10);
    const std::vector<std::u32string> words = reference::all_words(2, 6);
    ParseOptions options;
    options.syntax = Syntax::textbook;
    reference::TreeOptions simple;
    simple.counts = simple.sets = simple.plus_and_optional = false;
    for (int round = 0; round < 1500; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 16, simple);
        expect_agreement(*tree, reference::print_textbook(*tree, random), options, words);
    }
}

// std::regex backtracks. Expressions and words are kept short, and repetitions are not nested deeply: with GCC 13,
// matching (((q?){1,}){3,4}){3,} against words of up to four symbols did not end within six minutes.
TEST(Agreement, StdRegex) {
    std::mt19937 random(11);
    const std::vector<std::u32string> words = reference::all_words(3, 4);
    int compared = 0;
    while (compared < 600) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + random() % 9);
        const std::string text = reference::print_standard(*tree, &random, true);
        if (text.size() > 31 || reference::repetition_depth(*tree) > 2) continue;
        SCOPED_TRACE(text);
        ++compared;
        const std::regex expected(text, std::regex::ECMAScript);
        const Automaton automaton = convert(Pattern(text), AutomatonKind::minimal_dfa);
        for (const std::u32string& word : words)
            ASSERT_EQ(static_cast<bool>(match(automaton, word)), std::regex_match(encode_utf8(word), expected))
                << quote_word(word);
    }
}
