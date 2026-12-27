#include <gtest/gtest.h>

#include <random>
#include <set>

#include "reference.hpp"
#include "regauto/convert.hpp"
#include "regauto/match.hpp"

using namespace regauto;

namespace {

Automaton minimal(const std::string& text, const std::string& alphabet) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse(alphabet);
    return convert(Pattern(text, options), AutomatonKind::minimal_dfa);
}

/// Marks pairs of states that some word tells apart, starting from the empty word, until nothing changes. True if all
/// pairs get marked. Works on a complete automaton.
bool all_pairs_distinguished(const Automaton& dfa) {
    const std::size_t n = dfa.state_count();
    std::vector<std::vector<bool>> marked(n, std::vector<bool>(n, false));
    for (StateId a = 0; a < n; ++a)
        for (StateId b = 0; b < n; ++b) marked[a][b] = dfa.accepting(a) != dfa.accepting(b);
    for (bool changed = true; changed;) {
        changed = false;
        for (StateId a = 0; a < n; ++a)
            for (StateId b = 0; b < a; ++b)
                for (ClassId on = 0; on < dfa.alphabet().size() && !marked[a][b]; ++on)
                    if (marked[*dfa.next(a, on)][*dfa.next(b, on)]) marked[a][b] = marked[b][a] = changed = true;
    }
    for (StateId a = 0; a < n; ++a)
        for (StateId b = 0; b < a; ++b)
            if (!marked[a][b]) return false;
    return true;
}

} // namespace

struct Size {
    const char* expression;
    const char* alphabet;
    std::size_t complete;
    std::size_t trimmed;
};

class MinimalSize : public testing::TestWithParam<Size> {};
TEST_P(MinimalSize, EqualsTheNumberOfResidualLanguages) {
    SCOPED_TRACE(GetParam().expression);
    const Automaton automaton = minimal(GetParam().expression, GetParam().alphabet);
    EXPECT_EQ(automaton.state_count(), GetParam().trimmed);
    EXPECT_EQ(complete(automaton).state_count(), GetParam().complete);
}
INSTANTIATE_TEST_SUITE_P(
    Minimize, MinimalSize,
    testing::Values(Size{"p", "pq", 3, 2}, Size{"p*", "pq", 2, 1}, Size{"()", "p", 2, 1}, Size{"(p|q)*", "pq", 1, 1},
                    Size{"(p*q*)*", "pq", 1, 1}, Size{"(p|q)*p", "pq", 2, 2}, Size{"pq|qq", "pq", 4, 3},
                    Size{"(pp|q)*", "pq", 3, 2}, Size{"p*q*", "pq", 3, 2}, Size{"p?q+", "pq", 4, 3},
                    Size{"(pq)+", "pq", 4, 3}, Size{"p(qp)*", "pq", 3, 2}, Size{"(p|q){3}", "pq", 5, 4},
                    Size{"p{2,4}", "p", 6, 5}, Size{"(pp)*|(ppp)*", "p", 6, 6}, Size{"[pq]*pp[pq]*", "pq", 3, 3},
                    Size{"kp|mp|np", "kmnp", 4, 3}, Size{"u(vw)*", "uvw", 4, 3}, Size{"(p|q)*p(p|q){2}", "pq", 8, 8},
                    Size{"(p|q)*p(p|q){3}", "pq", 16, 16}));

TEST(Minimize, NoTwoStatesAreEquivalentAndTheSizeAgreesWithDoubleReversal) {
    std::mt19937 random(7);
    std::size_t largest = 0;
    for (int round = 0; round < 1500; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 14);
        const std::string text = reference::print_standard(*tree, &random);
        SCOPED_TRACE(text);
        const Automaton first = to_epsilon_nfa(Pattern(text));
        const Automaton nfa = remove_epsilon(first);
        const Automaton dfa = determinize(first);
        const Automaton smallest = minimize(dfa);
        const Automaton full = complete(smallest);
        ASSERT_LE(smallest.state_count(), dfa.state_count());
        ASSERT_TRUE(all_pairs_distinguished(full));
        // Over all of Unicode; the three letters of the tests represent every class.
        ASSERT_EQ(full.state_count(), reference::minimal_size_by_reversal(nfa, 3));
        largest = std::max(largest, full.state_count());
        // Other ways lead to the same automaton.
        ASSERT_EQ(minimize(determinize(nfa)), smallest);
        ASSERT_EQ(minimize(complete(dfa)), smallest);
        ASSERT_EQ(minimize(smallest), smallest);
        ASSERT_EQ(minimize(full), smallest);
    }
    EXPECT_GE(largest, 15u);
}

TEST(Minimize, EquivalentExpressionsGiveIdenticalAutomata) {
    const char* const pairs[][2] = {
        {"(p|q)*", "(p*q*)*"}, {"p(qp)*", "(pq)*p"},     {"kp|mp|np", "[kmn]p"},      {"p+", "pp*"},
        {"p?", "()|p"},        {"p{2,3}", "pp|ppp"},     {"(p*)*", "p*"},             {"[^p]|p", "."},
        {"pq|pr", "p(r|q)"},   {"(p|())(q|())", "p?q?"}, {"\\d|[a-f]", "[0-9a-f]"},   {"(pq|q)*", "(p?q)*"},
        {"p[^\\d\\D]", "[^\\d\\D]"},
    };
    for (const auto& pair : pairs) {
        SCOPED_TRACE(pair[0]);
        EXPECT_EQ(convert(Pattern(pair[0]), AutomatonKind::minimal_dfa),
                  convert(Pattern(pair[1]), AutomatonKind::minimal_dfa));
    }
}

TEST(Minimize, SymbolsThatTheLanguageDoesNotDistinguishAreJoined) {
    const Automaton automaton = convert(Pattern("kp|mp|np"), AutomatonKind::minimal_dfa);
    ASSERT_EQ(automaton.alphabet().size(), 3u);
    EXPECT_EQ(automaton.alphabet().label(1), "[kmn]");
}

// A chain is the bad case for refinement in rounds: every round splits off one state only.
TEST(Minimize, LongChainsAreFast) {
    Limits limits;
    const Automaton dfa = convert(Pattern("(p{9999}){9}q"), AutomatonKind::dfa, limits);
    EXPECT_EQ(minimize(dfa).state_count(), 9u * 9999u + 2u);
}
