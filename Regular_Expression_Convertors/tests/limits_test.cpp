#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <sstream>

#include "regauto/compare.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"
#include "regauto/match.hpp"
#include "regauto/render.hpp"

using namespace regauto;

namespace {

template <class Action>
std::optional<ErrorKind> error_of(const Action& action) {
    try {
        action();
    } catch (const Error& error) {
        return error.kind();
    }
    return std::nullopt;
}

std::string repeated(const std::string& part, std::size_t count) {
    std::string text;
    text.reserve(part.size() * count);
    for (std::size_t i = 0; i < count; ++i) text += part;
    return text;
}

constexpr std::size_t deep = 200000;

} // namespace

// The language "the symbol k places before the end is p" needs 2^k states.
TEST(Limits, StateExplosion) {
    const auto family = [](int tail) { return Pattern("(p|q)*p" + repeated("(p|q)", static_cast<std::size_t>(tail))); };
    ParseOptions options;
    options.alphabet = SymbolSet::parse("pq");
    for (int tail : {0, 1, 5, 10, 13}) {
        const Automaton automaton = convert(family(tail), AutomatonKind::minimal_dfa);
        EXPECT_EQ(automaton.state_count(), std::size_t{2} << tail);
    }
    EXPECT_EQ(error_of([&] { convert(family(17), AutomatonKind::dfa); }), ErrorKind::state_limit);
    EXPECT_EQ(error_of([&] { convert(family(22), AutomatonKind::minimal_dfa); }), ErrorKind::state_limit);
    EXPECT_EQ(error_of([&] { compare(family(22), family(23)); }), ErrorKind::state_limit);
    Limits limits;
    limits.max_states = 300000;
    EXPECT_EQ(convert(family(17), AutomatonKind::dfa, limits).state_count(), 262144u);
    // The other representations stay small.
    EXPECT_LT(convert(family(22), AutomatonKind::nfa).state_count(), 100u);
}

TEST(Limits, EveryAutomatonIsBounded) {
    Limits limits;
    limits.max_states = 10;
    const Pattern pattern("pqpqpqpqpq");
    for (AutomatonKind kind : {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa}) {
        limits.max_states = 11;
        EXPECT_EQ(convert(pattern, kind, limits).state_count(), 11u);
        limits.max_states = 10;
        EXPECT_EQ(error_of([&] { convert(pattern, kind, limits); }), ErrorKind::state_limit);
    }
    const Automaton first = to_epsilon_nfa(pattern);
    EXPECT_EQ(error_of([&] { remove_epsilon(first, limits); }), ErrorKind::state_limit);
    EXPECT_EQ(error_of([&] { determinize(first, limits); }), ErrorKind::state_limit);
    limits.max_states = 11;
    EXPECT_EQ(error_of([&] { complete(determinize(first), limits); }), ErrorKind::state_limit);
    limits = {};
    limits.max_transitions = 9;
    EXPECT_EQ(error_of([&] { to_epsilon_nfa(pattern, limits); }), ErrorKind::transition_limit);
    EXPECT_EQ(error_of([&] { remove_epsilon(first, limits); }), ErrorKind::transition_limit);
    EXPECT_EQ(error_of([&] { determinize(first, limits); }), ErrorKind::transition_limit);
}

TEST(Limits, MessageNamesTheAutomatonAndTheLimit) {
    Limits limits;
    limits.max_states = 5;
    try {
        convert(Pattern("(p|q)*p(p|q)(p|q)"), AutomatonKind::epsilon_nfa, limits);
        ADD_FAILURE();
    } catch (const Error& error) {
        EXPECT_STREQ(error.what(), "the epsilon-NFA has more states than the limit of 5");
    }
}

TEST(Limits, WrittenOutRepetitions) {
    EXPECT_EQ(error_of([] { Pattern("((p{1000}){1000}){1000}"); }), ErrorKind::expression_limit);
    EXPECT_EQ(error_of([] { Pattern("p" + repeated("{2}", 5000)); }), ErrorKind::expression_limit);
    EXPECT_EQ(error_of([] { Pattern("p" + repeated("{10000}", 50)); }), ErrorKind::expression_limit);
    ParseOptions options;
    options.limits.max_repetition = 5;
    EXPECT_EQ(error_of([&] { Pattern("p{6}", options); }), ErrorKind::repetition_limit);
    EXPECT_NO_THROW(Pattern("p{5}", options));
    // Parts without a symbol cost states as well.
    EXPECT_EQ(error_of([] { to_epsilon_nfa(Pattern("(()?){9000}{50}")); }), ErrorKind::state_limit);
    EXPECT_EQ(convert(Pattern("p{10000}"), AutomatonKind::minimal_dfa).state_count(), 10001u);
}

// What is stored while reading is bounded, not only what is left at the end.
TEST(Limits, LongExpressionsAreRefusedWhileReading) {
    ParseOptions options;
    options.limits.max_expression = 1000;
    const auto refused_at = [&](const std::string& text) -> std::size_t {
        try {
            Pattern pattern(text, options);
        } catch (const Error& error) {
            EXPECT_EQ(error.kind(), ErrorKind::expression_limit) << error.what();
            return error.position()->character;
        }
        return 0;
    };
    EXPECT_EQ(refused_at(repeated("p", 999)), 0u);
    EXPECT_EQ(refused_at(repeated("p", deep)), 1001u);
    EXPECT_EQ(refused_at("p" + repeated("|p", deep)), 2001u);
    EXPECT_LE(refused_at(repeated("(", deep)), 1002u);
    EXPECT_GE(refused_at(repeated("(", deep)), 1000u);
    // Repeating zero times costs nothing later, but the part is there.
    EXPECT_NE(refused_at(repeated("(p{100}){0}", 100)), 0u);
}

TEST(Limits, SubsetMemory) {
    Limits limits;
    limits.max_set_memory = 1000;
    EXPECT_EQ(error_of([&] { convert(Pattern("(p|q)*p(p|q){12}"), AutomatonKind::dfa, limits); }),
              ErrorKind::memory_limit);
}

TEST(Limits, TablesThatNobodyCanRead) {
    RenderOptions options;
    options.limits.max_transitions = 20;
    EXPECT_EQ(error_of([&] { render(convert(Pattern("p{30}"), AutomatonKind::dfa), Format::table, options); }),
              ErrorKind::transition_limit);
}

// A cell with many targets goes over many lines, so a table can be much longer than its number of states.
TEST(Limits, CrowdedTables) {
    const std::string text = "(p?){200}" + repeated("p?q?r?s?t?", 40);
    const Automaton automaton = convert(Pattern(text), AutomatonKind::nfa);
    const std::string table = render(automaton, Format::table);
    const auto lines = static_cast<std::size_t>(std::count(table.begin(), table.end(), '\n'));
    ASSERT_GT(lines, 5 * automaton.state_count());
    RenderOptions options;
    options.limits.max_transitions = 6 * lines / 2;
    std::ostringstream out;
    EXPECT_EQ(error_of([&] { render(out, automaton, Format::table, options); }), ErrorKind::transition_limit);
    EXPECT_TRUE(out.str().empty());
    options.limits.max_transitions = 6 * lines;
    EXPECT_EQ(render(automaton, Format::table, options), table);
}

// Reading, converting and freeing must not use the call stack in proportion to the input.
TEST(Depth, Parentheses) {
    const Pattern pattern(repeated("(", deep) + "p" + repeated(")", deep));
    EXPECT_EQ(convert(pattern, AutomatonKind::minimal_dfa).state_count(), 2u);
    EXPECT_EQ(error_of([] { Pattern(repeated("(", deep)); }), ErrorKind::unclosed_group);
    // Groups that cannot be dropped while reading.
    const Pattern nested(repeated("(p", deep / 10) + "q" + repeated(")", deep / 10));
    EXPECT_TRUE(match(to_epsilon_nfa(nested), std::string(deep / 10, 'p') + "q"));
}

TEST(Depth, Stars) {
    const Pattern pattern("p" + repeated("*", deep));
    EXPECT_EQ(error_of([&] { to_epsilon_nfa(pattern); }), ErrorKind::state_limit);
    Limits limits;
    limits.max_states = 1000000;
    EXPECT_EQ(convert(pattern, AutomatonKind::minimal_dfa, limits),
              convert(Pattern("p*"), AutomatonKind::minimal_dfa));
}

TEST(Depth, Alternatives) {
    const Pattern pattern("p" + repeated("|p", deep));
    EXPECT_EQ(error_of([&] { to_epsilon_nfa(pattern); }), ErrorKind::state_limit);
    Limits limits;
    limits.max_states = 1000000;
    EXPECT_EQ(convert(pattern, AutomatonKind::minimal_dfa, limits), convert(Pattern("p"), AutomatonKind::minimal_dfa));
}

TEST(Depth, Concatenations) {
    const std::string text = repeated("p", 90000);
    EXPECT_EQ(convert(Pattern(text), AutomatonKind::minimal_dfa).state_count(), 90001u);
    EXPECT_EQ(error_of([] { to_epsilon_nfa(Pattern(repeated("p", deep))); }), ErrorKind::state_limit);
}

TEST(Size, ManyStarsInARow) {
    const Pattern pattern(repeated("p*", 4000));
    EXPECT_EQ(convert(pattern, AutomatonKind::minimal_dfa).state_count(), 1u);
}

TEST(Size, ManyDifferentSymbols) {
    // Every symbol of the text is a class of its own; unions of them share their future.
    std::string text = "(";
    for (char32_t symbol = 0x4E00; symbol < 0x4E00 + 5000; ++symbol) {
        if (symbol != 0x4E00) text += "|";
        text += "\\u{" + [symbol] {
            char digits[16];
            std::snprintf(digits, sizeof digits, "%X", static_cast<unsigned>(symbol));
            return std::string(digits);
        }() + "}";
    }
    text += ")*";
    EXPECT_EQ(convert(Pattern(text), AutomatonKind::minimal_dfa),
              convert(Pattern("[\\u{4E00}-\\u{6187}]*"), AutomatonKind::minimal_dfa));
}
