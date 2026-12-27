#include "regauto/match.hpp"

#include <gtest/gtest.h>

#include <thread>

#include "regauto/convert.hpp"
#include "regauto/error.hpp"

using namespace regauto;

namespace {
constexpr AutomatonKind every_kind[] = {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa,
                                        AutomatonKind::minimal_dfa};
}

TEST(Match, TellsWhyAWordWasRejected) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse("pq");
    const Pattern pattern("pq*", options);
    for (AutomatonKind kind : every_kind) {
        const Automaton automaton = convert(pattern, kind);
        const auto expect = [&](std::string_view word, Verdict verdict, std::size_t consumed) {
            const MatchResult result = match(automaton, word);
            EXPECT_EQ(result.verdict, verdict) << word;
            EXPECT_EQ(result.consumed, consumed) << word;
            EXPECT_EQ(static_cast<bool>(result), verdict == Verdict::accepted);
        };
        expect("pqq", Verdict::accepted, 3);
        expect("", Verdict::not_accepting, 0);
        expect("pqpq", Verdict::stuck, 2);
        expect("pqx", Verdict::outside_alphabet, 2);
    }
}

TEST(Match, TraceShowsTheStatesAfterEverySymbol) {
    // NFA of (p|q)*pq by hand: the states stand for the positions of the letters.
    const Automaton nfa = convert(Pattern("(p|q)*pq"), AutomatonKind::nfa);
    regauto::Run run(nfa); // inside a test, Run alone is a member of the test class
    EXPECT_EQ(run.states(), std::vector<StateId>{0});
    EXPECT_EQ(run.step(U'p'), Verdict::accepted);
    EXPECT_EQ(run.states().size(), 2u);
    EXPECT_FALSE(run.accepting());
    EXPECT_EQ(run.step(U'q'), Verdict::accepted);
    EXPECT_TRUE(run.accepting());
    EXPECT_EQ(run.step(U'!'), Verdict::stuck);
    EXPECT_TRUE(run.states().empty());
    EXPECT_EQ(run.step(U'p'), Verdict::stuck); // and stays there
}

TEST(Match, InvalidUtf8InAWordIsAnError) {
    const Automaton automaton = convert(Pattern(".*"), AutomatonKind::dfa);
    EXPECT_THROW(match(automaton, std::string_view("p\xFF")), Error);
}

// Backtracking matchers need exponential time here.
TEST(Match, TimeIsLinear) {
    const Pattern pattern("(p*)*q");
    std::u32string word(100000, U'p');
    for (AutomatonKind kind : every_kind) {
        const Automaton automaton = convert(pattern, kind);
        EXPECT_FALSE(match(automaton, word));
        EXPECT_TRUE(match(automaton, word + U"q"));
    }
}

TEST(Match, AutomataCanBeSharedBetweenThreads) {
    const Automaton automaton = convert(Pattern("(p|q)*p(p|q){3}"), AutomatonKind::nfa);
    std::vector<int> accepted(4, 0);
    std::vector<std::thread> threads;
    for (int& count : accepted)
        threads.emplace_back([&automaton, &count] {
            for (int i = 0; i < 200; ++i) count += match(automaton, std::string_view("qqpqqq")) ? 1 : 0;
        });
    for (std::thread& thread : threads) thread.join();
    for (int count : accepted) EXPECT_EQ(count, 200);
}
