#include "behavioral/interpreter.hpp"
#include "behavioral/lessons.hpp"
#include "common/errors.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <random>

namespace {

using namespace patterns::interpreter;
using patterns::InputError;
using support::contains;
using support::message_of;

Ways ways_of(const std::string& text, Context context = {}) { return parse(text)->evaluate(context); }

std::string error(const std::string& text) {
    return message_of<InputError>([&] { ways_of(text); });
}

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "interpreter"});
    return support::run({patterns::behavioral_lessons()}, arguments);
}

std::string repeated(const std::string& part, int times) {
    std::string result;
    for (int i = 0; i < times; ++i) result += part;
    return result;
}

TEST(InterpreterTest, EachRuleAlone) {
    EXPECT_EQ(ways_of("3"), (Ways{{3, 1}}));
    EXPECT_EQ(ways_of("d2"), (Ways{{1, 1}, {2, 1}}));
    EXPECT_EQ(ways_of("2d2"), (Ways{{2, 1}, {3, 2}, {4, 1}}));
    EXPECT_EQ(ways_of("best 1 of 2d2"), (Ways{{1, 1}, {2, 3}}));
    EXPECT_EQ(ways_of("worst 1 of 2d2"), (Ways{{1, 3}, {2, 1}}));
    EXPECT_EQ(ways_of("3 * 1d2"), (Ways{{3, 1}, {6, 1}}));
    EXPECT_EQ(ways_of("0 * 1d2"), (Ways{{0, 2}}));
    EXPECT_EQ(ways_of("1d2 + 5"), (Ways{{6, 1}, {7, 1}}));
    EXPECT_EQ(ways_of("5 - 1d2"), (Ways{{3, 1}, {4, 1}}));
    EXPECT_EQ(ways_of("1 - 1d2"), (Ways{{-1, 1}, {0, 1}}));
}

TEST(InterpreterTest, WhatBindsStronger) {
    EXPECT_EQ(ways_of("10 - 3 - 2"), (Ways{{5, 1}}));
    EXPECT_EQ(ways_of("10 - (3 - 2)"), (Ways{{9, 1}}));
    EXPECT_EQ(ways_of("2 * 3 + 4"), (Ways{{10, 1}}));
    EXPECT_EQ(ways_of("2 * (3 + 4)"), (Ways{{14, 1}}));
    EXPECT_EQ(ways_of("4 + 2 * 3"), (Ways{{10, 1}}));
    EXPECT_EQ(ways_of("2 * 3 * 1d2"), (Ways{{6, 1}, {12, 1}}));
    EXPECT_EQ(ways_of("best 1 of 2d2 + 1"), (Ways{{2, 1}, {3, 3}}));
    EXPECT_EQ(ways_of("((1d2))"), ways_of("1d2"));
}

/// Twice the same throw is something else than two throws.
TEST(InterpreterTest, AMultipleIsThrownOnce) {
    EXPECT_EQ(ways_of("2 * 1d2"), (Ways{{2, 1}, {4, 1}}));
    EXPECT_EQ(ways_of("1d2 + 1d2"), (Ways{{2, 1}, {3, 2}, {4, 1}}));
}

TEST(InterpreterTest, SpellingsOfTheSame) {
    EXPECT_EQ(ways_of("\t2D6+1 "), ways_of("2d6 + 1"));
    EXPECT_EQ(ways_of("2*(1d6+1)"), ways_of("2 * ( 1d6 + 1 )"));
    EXPECT_EQ(ways_of("best 3 of 4d6\n+\r\n1"), ways_of("best 3 of 4d6 + 1"));
    EXPECT_EQ(ways_of("002d06"), ways_of("2d6"));
}

TEST(InterpreterTest, TheContextGivesTheNamesTheirMeaning) {
    const ExpressionPtr expression = parse("hit + 1");
    Context sword;
    sword.define("hit", ways_of("1d2"));
    Context club;
    club.define("hit", ways_of("7"));
    EXPECT_EQ(expression->evaluate(sword), (Ways{{2, 1}, {3, 1}}));
    EXPECT_EQ(expression->evaluate(club), (Ways{{8, 1}}));
    Context nothing;
    EXPECT_EQ(message_of<InputError>([&] { expression->evaluate(nothing); }),
              "position 1: the name \"hit\" has no meaning");

    // A name that stands twice is thrown twice.
    EXPECT_EQ(ways_of("hit + hit", sword), ways_of("2d2"));
    EXPECT_THROW(sword.define("hit", {{1, 1}}), std::invalid_argument);
    EXPECT_EQ(sword.find("hit")->size(), 2U);
}

TEST(InterpreterTest, MessagesNameThePosition) {
    const std::pair<const char*, const char*> cases[] = {
        {"", "position 1: a number, dice, a name"},
        {"   ", "position 4: a number, dice, a name"},
        {"1 +", "position 4: a number, dice, a name"},
        {"+ 1", "position 1: a number, dice, a name"},
        {"1 - - 1", "position 5: a number, dice, a name"},
        {"()", "position 2: a number, dice, a name"},
        {"of 3d6", "position 1: a number, dice, a name"},
        {"(1d6", "position 5: the bracket from position 1 is not closed"},
        {"1 + (2 + (3)", "position 13: the bracket from position 5 is not closed"},
        {"(1d6 2)", "position 6: \"2\" does not fit here"},
        {"1d6)", "position 4: \")\" does not fit here"},
        {"2 d6", "position 3: \"d6\" does not fit here"},
        {"2d6 * 3", "position 5: only a whole number can stand in front of *"},
        {"(2) * 3", "position 5: only a whole number can stand in front of *"},
        {"2x6", "position 1: \"2x6\" is neither a number nor dice"},
        {"1 + 2d", "position 5: \"2d\" is neither a number nor dice"},
        {"2d6d6", "position 1: \"2d6d6\" is neither a number nor dice"},
        {"0d6", "position 1: at least one die"},
        {"1 + 2d1", "position 5: dice have 2 to 100 sides, not 1"},
        {"2d101", "position 1: dice have 2 to 100 sides, not 101"},
        {"best of 4d6", "position 6: a whole number is missing"},
        {"best 3 4d6", "position 8: the word \"of\" is missing"},
        {"best 3 of 7", "position 11: dice such as 4d6 are missing"},
        {"best 3 of (4d6)", "position 11: dice such as 4d6 are missing"},
        {"1 + best 5 of 4d6", "position 5: 5 of 4 dice cannot be kept"},
        {"worst 0 of 4d6", "position 1: 0 of 4 dice cannot be kept"},
        {"1d6 & 1", "position 5: unknown character \"&\""},
        {"1d6 + \xc3\xa4", "position 7: unknown character \"\xc3\xa4\""},
        {"1d6 \xff", "position 5: unknown character \"\xef\xbf\xbd\""},
        {"1.5", "position 2: unknown character \".\""},
        {"1 + strength", "position 5: the name \"strength\" has no meaning"},
        {"Best 3 of 4d6", "position 6: \"3\" does not fit here"},  // the words are written in small letters
    };
    for (const auto& [text, message] : cases) {
        EXPECT_EQ(error(text).substr(0, std::string(message).size()), message) << text;
    }
    EXPECT_EQ(error(std::string("1d6\0", 4)), "position 4: unknown character \"\\x00\"");
}

TEST(InterpreterTest, NothingBeyondTheLimits) {
    EXPECT_EQ(ways_of("1000000"), (Ways{{1'000'000, 1}}));
    EXPECT_TRUE(contains(error("1000001"), "position 1: \"1000001\" is too large"));
    EXPECT_TRUE(contains(error("1 + 99999999999999999999"), "position 5: \"99999999999999999999\" is too large"));
    EXPECT_TRUE(contains(error("1000000 + 1"), "position 11: a value would not lie between -1000000 and 1000000"));
    EXPECT_EQ(ways_of("0 - 1000000"), (Ways{{-1'000'000, 1}}));
    EXPECT_TRUE(contains(error("0 - 1000000 - 1"), "position 15: a value would not lie"));
    EXPECT_EQ(ways_of("1000 * 1000").size(), 1U);
    EXPECT_TRUE(contains(error("1 + 1001 * 1000"), "position 5: a value would not lie"));

    // 10^12 throws are exactly possible, once as a sum, once as a selection.
    EXPECT_EQ(throws(ways_of("6d100")), most_throws);
    EXPECT_EQ(throws(ways_of("best 2 of 6d100")), most_throws);
    EXPECT_EQ(throws(ways_of("39d2")), std::int64_t{1} << 39);
    EXPECT_TRUE(contains(error("40d2"), "position 1: more than 1000000000000 different throws"));
    EXPECT_TRUE(contains(error("1 + best 1 of 40d2"), "position 5: more than 1000000000000 different throws"));
    EXPECT_TRUE(contains(error("6d100 + 1d2"), "position 9: more than 1000000000000 different throws"));
    EXPECT_TRUE(contains(error("1000000d100"), "position 1: more than 1000000000000 different throws"));
    EXPECT_TRUE(contains(error("worst 1 of 1000000d100"), "position 1: more than 1000000000000 different throws"));

    // All steps together are limited, also those behind a name.
    const std::string wide = "10000 * 1d99 + 100 * 1d99 + 1d99";
    Context context;
    context.define("wide", ways_of(wide));
    EXPECT_EQ(context.find("wide")->size(), 970'299U);
    parse("wide")->evaluate(context);
    parse(wide)->evaluate(context);
    const std::string too_much = "position 1: the calculation needs more than 2000000 steps";
    EXPECT_EQ(message_of<InputError>([&] { parse("wide")->evaluate(context); }), too_much);
    EXPECT_EQ(error("1 * 1 * (" + wide + ")"), too_much);
}

TEST(InterpreterTest, DeepNestingIsRefusedAndLongSumsAreNot) {
    const auto nested = [](int levels) { return repeated("(", levels) + "1" + repeated(")", levels); };
    EXPECT_EQ(ways_of(nested(100)), (Ways{{1, 1}}));
    EXPECT_EQ(error(nested(101)), "position 102: more than 100 levels inside each other");
    EXPECT_TRUE(contains(error(repeated("(", 100'000)), "more than 100 levels"));
    EXPECT_EQ(ways_of(repeated("1 * ", 100) + "1"), (Ways{{1, 1}}));
    EXPECT_TRUE(contains(error(repeated("1*", 100'000) + "1"), "more than 100 levels"));
    // Brackets that have been closed do not count.
    EXPECT_EQ(ways_of("(1)" + repeated(" + (1)", 999)), (Ways{{1000, 1}}));
    EXPECT_EQ(ways_of("0" + repeated("+1", 100'000)), (Ways{{100'000, 1}}));
}

TEST(InterpreterTest, WhatOneWantsToKnow) {
    const Ways ways = {{-3, 1}, {0, 2}, {4, 1}};
    EXPECT_EQ(throws(ways), 4);
    EXPECT_EQ(reaching(ways, -4), 4);
    EXPECT_EQ(reaching(ways, -3), 4);
    EXPECT_EQ(reaching(ways, -2), 3);
    EXPECT_EQ(reaching(ways, 4), 1);
    EXPECT_EQ(reaching(ways, 5), 0);
    EXPECT_EQ(mean(ways).above, 1);
    EXPECT_EQ(mean(ways).below, 4);
    const Fraction negative = mean(ways_of("0 - 1d2"));
    EXPECT_EQ(negative.above, -3);
    EXPECT_EQ(negative.below, 2);
    // The largest sum that can occur: 10^6 in each of 10^12 throws.
    const Fraction largest = mean({{largest_value, most_throws}});
    EXPECT_EQ(largest.above, 1'000'000);
    EXPECT_EQ(largest.below, 1);
}

TEST(InterpreterTest, Decimals) {
    EXPECT_EQ(decimal({1, 3}, 4), "0.3333");
    EXPECT_EQ(decimal({2, 3}, 4), "0.6667");
    EXPECT_EQ(decimal({-2, 3}, 2), "-0.67");
    EXPECT_EQ(decimal({1, 8}, 2), "0.13");  // a half goes away from zero, although 0.125 cannot be told from it
    EXPECT_EQ(decimal({-1, 8}, 2), "-0.13");
    EXPECT_EQ(decimal({1, 200}, 2), "0.01");
    EXPECT_EQ(decimal({1, 201}, 2), "0.00");
    EXPECT_EQ(decimal({-1, 201}, 2), "0.00");  // no -0.00
    EXPECT_EQ(decimal({-1, 200}, 2), "-0.01");
    EXPECT_EQ(decimal({9999, 1000}, 2), "10.00");
    EXPECT_EQ(decimal({5, 2}, 0), "3");
    EXPECT_EQ(decimal({7, 1}, 4), "7.0000");
    EXPECT_EQ(decimal({100'000'000'000'000, 1'000'000'000'000}, 2), "100.00");
    EXPECT_EQ(decimal({999'999'999'999, 1'000'000'000'000}, 4), "1.0000");
    EXPECT_EQ(decimal({999'999'999'999, 1'000'000'000'000}, 6), "1.000000");
}

/// An expression as text, together with a function that calculates its value from the numbers on all its dice.
struct Sample {
    std::string text;
    std::vector<int> dice;  // the sides of each die
    std::function<int(const int*)> value;
};

class Samples {
public:
    explicit Samples(unsigned seed) : random_(seed) {}

    Sample sum(int depth) {
        Sample result = product(depth);
        for (int more = below(3); more > 0; --more) {
            const Sample next = product(depth);
            const bool minus = below(2) == 0;
            result.text += (minus ? " - " : " + ") + next.text;
            const std::size_t offset = result.dice.size();
            result.dice.insert(result.dice.end(), next.dice.begin(), next.dice.end());
            result.value = [left = result.value, right = next.value, offset, minus](const int* dice) {
                return minus ? left(dice) - right(dice + offset) : left(dice) + right(dice + offset);
            };
        }
        return result;
    }

private:
    int below(int limit) { return static_cast<int>(random_() % static_cast<unsigned>(limit)); }

    Sample product(int depth) {
        if (below(4) != 0) return single(depth);
        const int factor = below(4);
        Sample result = product(depth);
        result.text = std::to_string(factor) + " * " + result.text;
        result.value = [factor, once = result.value](const int* dice) { return factor * once(dice); };
        return result;
    }

    Sample single(int depth) {
        const int kind = below(depth > 0 ? 5 : 4);
        if (kind == 0) {
            const int number = below(12);
            return {std::to_string(number), {}, [number](const int*) { return number; }};
        }
        if (kind == 4) {
            Sample result = sum(depth - 1);
            result.text = "(" + result.text + ")";
            return result;
        }
        const int count = 1 + below(3);
        const int sides = 2 + below(4);
        const std::string text = std::to_string(count) + "d" + std::to_string(sides);
        const int kept = kind == 1 ? count : 1 + below(count);
        const std::string selection = std::string(kind == 2 ? "best " : "worst ") + std::to_string(kept) + " of ";
        const auto value = [=](const int* dice) {
            std::vector<int> shown(dice, dice + count);
            std::sort(shown.begin(), shown.end());
            if (kind == 2) std::reverse(shown.begin(), shown.end());
            int total = 0;
            for (int i = 0; i < kept; ++i) total += shown[static_cast<std::size_t>(i)];
            return total;
        };
        return {kind == 1 ? text : selection + text, std::vector<int>(static_cast<std::size_t>(count), sides), value};
    }

    std::mt19937 random_;
};

TEST(InterpreterTest, TheSameAsThrowingEverythingOnce) {
    Samples samples(5);
    int compared = 0;
    while (compared < 300) {
        const Sample sample = samples.sum(2);
        std::int64_t all = 1;
        for (const int sides : sample.dice) all = std::min<std::int64_t>(all * sides, 1'000'000);
        if (all > 20'000) continue;
        ++compared;

        Ways expected;
        std::vector<int> dice(sample.dice.size() + 1, 1);  // one more, which tells when all throws have been seen
        while (dice.back() == 1) {
            ++expected[sample.value(dice.data())];
            std::size_t die = 0;
            while (die < sample.dice.size() && dice[die] == sample.dice[die]) dice[die++] = 1;
            ++dice[die];
        }
        ASSERT_EQ(ways_of(sample.text), expected) << sample.text;
        ASSERT_EQ(throws(expected), all);
    }
}

TEST(InterpreterTest, Names) {
    for (const char* name : {"a", "hero", "Strength_2", "_", "d", "D", "d6x", "dice", "bestof"}) {
        EXPECT_TRUE(is_name(name)) << name;
    }
    for (const char* text : {"", "2a", "best", "worst", "of", "d6", "D20", "a b", "a-b", " a", "\xc3\xa4", "3"}) {
        EXPECT_FALSE(is_name(text)) << text;
    }
}

TEST(InterpreterTest, OptionsOfTheScene) {
    EXPECT_EQ(run({"--throw", "best 3 of 4d6", "--at-least", "18"}).out,
              "best 3 of 4d6\n  lowest 3, highest 18, mean 12.2446 (15869/1296)\n  at least 18: 21 of 1296, 1.62 %\n");
    EXPECT_EQ(run({"--throw", "9 - 1d2 * 1"}).status, 1);
    EXPECT_EQ(run({"--throw", "1d2 -\t2", "--list"}).out,
              "1d2 - 2\n  lowest -1, highest 0, mean -0.5000 (-1/2)\n  -1  1 of 2   50.00 %\n   0  1 of 2   50.00 %\n");
    EXPECT_EQ(run({"--throw", "2d6"}).out, "2d6\n  lowest 2, highest 12, mean 7\n");

    // Names can use those before them. Without --throw they are what is shown.
    const std::string named = "two\n  lowest 2, highest 4, mean 3\n";
    const auto names = run({"--let", "one=1d2", "--let", "two=one + one"});
    EXPECT_TRUE(contains(names.out, "one\n  lowest 1, highest 2,"));
    EXPECT_TRUE(contains(names.out, named));
    EXPECT_EQ(run({"--let", "one=1d2", "--let", "two=one + one", "--throw", "two"}).out, named);
    EXPECT_EQ(run({"--let", "two=one + one", "--let", "one=1d2"}).err,
              "patterns: in \"one + one\", position 1: the name \"one\" has no meaning\n");
}

TEST(InterpreterTest, NothingIsPrintedIfOneThrowIsWrong) {
    const auto result = run({"--throw", "1d6", "--throw", "1d"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err, "patterns: in \"1d\", position 1: \"1d\" is neither a number nor dice such as 2d6\n");
}

TEST(InterpreterTest, WrongDefinitions) {
    for (const char* definition : {"", "a", "=1", "best=1", "d6=1", "a b=1", "2=1"}) {
        const auto result = run({"--let", definition});
        EXPECT_EQ(result.status, 2) << definition;
        EXPECT_TRUE(contains(result.err, "is not of the form NAME=TEXT")) << result.err;
    }
    EXPECT_TRUE(contains(run({"--let", "a=1", "--let", "a=2"}).err, "option --let: \"a\" is given twice"));
    EXPECT_EQ(run({"--let", "a="}).status, 1);
}

}  // namespace
