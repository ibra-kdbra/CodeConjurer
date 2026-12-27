#include "regauto/convert.hpp"

#include <gtest/gtest.h>

#include <random>
#include <set>

#include "reference.hpp"
#include "regauto/error.hpp"
#include "regauto/match.hpp"

using namespace regauto;

namespace {

ParseOptions over(const std::string& alphabet) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse(alphabet);
    return options;
}

/// States must appear in the order in which a breadth-first walk meets them, with edges taken in order.
void expect_breadth_first(const Automaton& automaton) {
    ASSERT_EQ(automaton.start(), 0u);
    std::vector<bool> seen(automaton.state_count(), false);
    seen[0] = true;
    StateId next = 1;
    for (StateId state = 0; state < automaton.state_count() && state < next; ++state) {
        // Targets of one symbol are a set; what counts is that new ones get the next numbers.
        for (Edge edge : automaton.edges(state)) {
            if (seen[edge.to]) continue;
            ASSERT_EQ(edge.to, next);
            seen[next++] = true;
        }
    }
}

std::size_t reachable_states(const Automaton& automaton) {
    std::set<StateId> seen{automaton.start()};
    std::vector<StateId> todo{automaton.start()};
    while (!todo.empty()) {
        const StateId state = todo.back();
        todo.pop_back();
        for (Edge edge : automaton.edges(state))
            if (seen.insert(edge.to).second) todo.push_back(edge.to);
    }
    return seen.size();
}

} // namespace

TEST(EpsilonNfa, HasThePropertiesOfThompsonsConstruction) {
    std::mt19937 random(4);
    for (int round = 0; round < 1000; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 15);
        const std::string text = reference::print_standard(*tree, &random);
        SCOPED_TRACE(text);
        const Automaton automaton = to_epsilon_nfa(Pattern(text));
        ASSERT_EQ(automaton.kind(), AutomatonKind::epsilon_nfa);
        ASSERT_EQ(automaton.accepting_states().size(), 1u);
        const StateId accept = automaton.accepting_states().front();
        ASSERT_NE(accept, automaton.start());
        ASSERT_TRUE(automaton.edges(accept).empty());
        for (StateId state = 0; state < automaton.state_count(); ++state)
            for (Edge edge : automaton.edges(state)) ASSERT_NE(edge.to, automaton.start());
        expect_breadth_first(automaton);
    }
}

TEST(EpsilonNfa, GrowsLinearly) {
    std::string text = "p";
    std::size_t previous = to_epsilon_nfa(Pattern("(p|q)*p{3}")).state_count();
    const std::size_t step = to_epsilon_nfa(Pattern("(p|q)*p{3}(p|q)*p{3}")).state_count() - previous;
    text = "(p|q)*p{3}";
    for (int i = 0; i < 50; ++i) {
        text += "(p|q)*p{3}";
        const std::size_t count = to_epsilon_nfa(Pattern(text)).state_count();
        ASSERT_EQ(count, previous + step);
        previous = count;
    }
}

TEST(Nfa, HasNoEpsilonAndNoUselessState) {
    std::mt19937 random(5);
    for (int round = 0; round < 1000; ++round) {
        const std::string text = reference::print_standard(*reference::random_tree(random, 1 + round % 15), &random);
        SCOPED_TRACE(text);
        const Automaton automaton = convert(Pattern(text), AutomatonKind::nfa);
        ASSERT_EQ(automaton.kind(), AutomatonKind::nfa);
        for (StateId state = 0; state < automaton.state_count(); ++state)
            for (Edge edge : automaton.edges(state)) ASSERT_NE(edge.on, epsilon);
        ASSERT_EQ(reachable_states(automaton), automaton.state_count());
        expect_breadth_first(automaton);
    }
}

TEST(Dfa, IsDeterministicReachableAndNumbered) {
    std::mt19937 random(6);
    for (int round = 0; round < 1000; ++round) {
        const std::string text = reference::print_standard(*reference::random_tree(random, 1 + round % 15), &random);
        SCOPED_TRACE(text);
        const Pattern pattern(text);
        for (AutomatonKind kind : {AutomatonKind::dfa, AutomatonKind::minimal_dfa}) {
            const Automaton automaton = convert(pattern, kind);
            ASSERT_EQ(automaton.kind(), kind);
            for (const Automaton& shown : {automaton, complete(automaton)}) {
                for (StateId state = 0; state < shown.state_count(); ++state) {
                    std::set<ClassId> symbols;
                    for (Edge edge : shown.edges(state)) ASSERT_TRUE(symbols.insert(edge.on).second);
                }
                ASSERT_EQ(reachable_states(shown), shown.state_count());
                expect_breadth_first(shown);
            }
            ASSERT_TRUE(complete(automaton).complete());
            ASSERT_EQ(complete(complete(automaton)), complete(automaton));
        }
    }
}

TEST(Dfa, DeadStateIsLeftOutUnlessWanted) {
    const Automaton automaton = convert(Pattern("pq", over("pq")), AutomatonKind::dfa);
    EXPECT_FALSE(dead_state(automaton));
    EXPECT_FALSE(automaton.complete());
    const Automaton full = complete(automaton);
    EXPECT_EQ(full.state_count(), automaton.state_count() + 1);
    ASSERT_TRUE(dead_state(full));
    for (Edge edge : full.edges(*dead_state(full))) EXPECT_EQ(edge.to, *dead_state(full));
    // Nothing is missing from the automaton of all words, so nothing is added.
    const Automaton all = convert(Pattern("(p|q)*", over("pq")), AutomatonKind::minimal_dfa);
    EXPECT_TRUE(all.complete());
    EXPECT_EQ(complete(all), all);
}

TEST(EmptyLanguage, EveryConversionWorks) {
    for (const char* text : {"[^p]", "p[^p]", "[^p]p", "([^p]p)+", "p[^p]|[^p]", "[^\\d\\D]"}) {
        SCOPED_TRACE(text);
        const Pattern pattern(text, over("p"));
        for (AutomatonKind kind :
             {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa, AutomatonKind::minimal_dfa}) {
            const Automaton automaton = convert(pattern, kind);
            ASSERT_GE(automaton.state_count(), 1u);
            for (const char* word : {"", "p", "pp"}) EXPECT_FALSE(match(automaton, std::string_view(word)));
        }
        const Automaton minimal = convert(pattern, AutomatonKind::minimal_dfa);
        EXPECT_EQ(minimal.state_count(), 1u);
        EXPECT_EQ(minimal.transition_count(), 0u);
        EXPECT_EQ(complete(minimal).state_count(), 1u); // the start is the dead state
        EXPECT_TRUE(complete(minimal).complete());
    }
    // An impossible part does not hurt the rest.
    EXPECT_TRUE(match(convert(Pattern("p[^p]*|[^p]", over("p")), AutomatonKind::minimal_dfa), std::string_view("p")));
}

TEST(Automaton, CanBeBuiltByHand) {
    // Words over p and q in which every p is followed by q, written with an epsilon move back to the start.
    const Alphabet alphabet(SymbolSet::parse("pq"), {SymbolSet(U'p')});
    const ClassId p = *alphabet.find(U'p');
    const ClassId q = *alphabet.find(U'q');
    const Automaton automaton(AutomatonKind::epsilon_nfa, alphabet, 3, 2, {2},
                              {{2, p, 0}, {0, q, 1}, {1, epsilon, 2}, {2, q, 2}, {2, q, 2}});
    EXPECT_EQ(automaton.transition_count(), 4u);
    EXPECT_EQ(minimize(determinize(automaton)),
              convert(Pattern("(pq|q)*", over("pq")), AutomatonKind::minimal_dfa));
}

TEST(Automaton, SilentCyclesAreHarmless) {
    const Alphabet alphabet(SymbolSet::parse("p"));
    const Automaton automaton(AutomatonKind::epsilon_nfa, alphabet, 5, 0, {4},
                              {{0, epsilon, 1}, {1, epsilon, 2}, {2, epsilon, 1}, {2, epsilon, 3}, {3, epsilon, 3},
                               {3, 0, 3}, {3, epsilon, 4}, {1, epsilon, 0}});
    EXPECT_EQ(minimize(determinize(automaton)), convert(Pattern("p*", over("p")), AutomatonKind::minimal_dfa));
    EXPECT_EQ(minimize(determinize(remove_epsilon(automaton))),
              convert(Pattern("p*", over("p")), AutomatonKind::minimal_dfa));
}

TEST(Automaton, RefusesWhatBreaksItsPromise) {
    const Alphabet alphabet(SymbolSet::parse("p"));
    const auto make = [&](AutomatonKind kind, std::size_t states, StateId start, std::vector<StateId> accepting,
                          std::vector<Transition> transitions) {
        return Automaton(kind, alphabet, states, start, accepting, std::move(transitions));
    };
    EXPECT_THROW(make(AutomatonKind::nfa, 0, 0, {}, {}), Error);
    EXPECT_THROW(make(AutomatonKind::nfa, 1, 1, {}, {}), Error);
    EXPECT_THROW(make(AutomatonKind::nfa, 1, 0, {1}, {}), Error);
    EXPECT_THROW(make(AutomatonKind::nfa, 1, 0, {}, {{0, 0, 1}}), Error);
    EXPECT_THROW(make(AutomatonKind::nfa, 1, 0, {}, {{0, 1, 0}}), Error);
    EXPECT_THROW(make(AutomatonKind::nfa, 1, 0, {}, {{0, epsilon, 0}}), Error);
    EXPECT_THROW(make(AutomatonKind::dfa, 2, 0, {}, {{0, 0, 0}, {0, 0, 1}}), Error);
    EXPECT_THROW(make(AutomatonKind::minimal_dfa, 1, 0, {}, {}), Error);
    EXPECT_THROW(minimize(make(AutomatonKind::nfa, 1, 0, {}, {})), Error);
    EXPECT_THROW(complete(make(AutomatonKind::nfa, 1, 0, {}, {})), Error);
    EXPECT_NO_THROW(make(AutomatonKind::nfa, 2, 0, {}, {{0, 0, 0}, {0, 0, 1}}));
}

// Inputs that are easy to get wrong: long texts, letters beyond a and b, operator precedence, the empty word, spaces.
TEST(Conversion, BasicExpressionsMeanWhatTheySay) {
    const struct {
        const char* expression;
        std::vector<std::string> accepted;
        std::vector<std::string> rejected;
    } cases[] = {
        {"abc", {"abc"}, {"", "a", "ab", "abcc"}},
        {"a1b", {"a1b"}, {"a", "ab", "a1"}},
        {"a*", {"", "a", "aaa"}, {"b"}},
        {"a*|b", {"", "aa", "b"}, {"ab", "bb"}},
        {"ab", {"ab"}, {"a", "b", ""}},
        {"ab|a", {"ab", "a"}, {"aa", "b"}},
        {"a(b)*", {"a", "ab", "abb"}, {"", "b"}},
        {"a|b|a", {"a", "b"}, {"", "ab"}},
        {"()|a", {"", "a"}, {"aa"}},
        {"a b", {"a b"}, {"a", "ab"}},
        {"a|ba|ba|ba|b", {"a", "ba", "b"}, {"", "ab", "bab"}},
    };
    for (const auto& item : cases) {
        SCOPED_TRACE(item.expression);
        const Pattern pattern(item.expression);
        for (AutomatonKind kind :
             {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa, AutomatonKind::minimal_dfa}) {
            const Automaton automaton = convert(pattern, kind);
            for (const std::string& word : item.accepted) EXPECT_TRUE(match(automaton, word)) << word;
            for (const std::string& word : item.rejected) EXPECT_FALSE(match(automaton, word)) << word;
        }
    }
    const std::string letters(40, 'a');
    const Automaton automaton = convert(Pattern(letters), AutomatonKind::minimal_dfa);
    EXPECT_EQ(automaton.state_count(), 41u);
    EXPECT_TRUE(match(automaton, letters));
    EXPECT_FALSE(match(automaton, letters + "a"));
}

TEST(Conversion, SameInputGivesTheSameResult) {
    const std::string text = "(p|q)*p[^q]{2,3}|r+";
    for (AutomatonKind kind :
         {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa, AutomatonKind::minimal_dfa})
        EXPECT_EQ(convert(Pattern(text), kind), convert(Pattern(text), kind));
}
