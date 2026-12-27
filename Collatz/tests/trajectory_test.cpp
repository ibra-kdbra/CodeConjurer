#include "hailstone/trajectory.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "hailstone/number_text.hpp"
#include "hailstone/random_start.hpp"
#include "known_values.hpp"

using hailstone::Limits;
using hailstone::Natural;
using hailstone::parse_start;
using hailstone::Rule;
using hailstone::Status;
using hailstone::Summary;
using hailstone::summarize;
using hailstone::Walker;

namespace {

Summary walk(const Natural& start, Rule rule = Rule::standard, const Limits& limits = {}) {
    Walker walker(start, rule, limits);
    while (walker.advance()) {
    }
    return walker.summary();
}

void expect_equal(const Summary& a, const Summary& b) {
    EXPECT_EQ(a.start, b.start);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.steps, b.steps);
    EXPECT_EQ(a.odd_steps, b.odd_steps);
    EXPECT_EQ(a.even_steps, b.even_steps);
    EXPECT_EQ(a.peak, b.peak);
    EXPECT_EQ(a.peak_index, b.peak_index);
    EXPECT_EQ(a.stopping_time, b.stopping_time);
}

// The definition, written down as directly as possible.
Summary by_definition(const Natural& start, Rule rule) {
    Summary result;
    result.start = start;
    result.peak = start;
    Natural value = start;
    while (value != 1) {
        if (value.is_even()) {
            value = value >> 1;
            ++result.even_steps;
        } else {
            value = value + value + value + 1;
            if (rule == Rule::shortcut) value = value >> 1;
            ++result.odd_steps;
        }
        ++result.steps;
        if (value > result.peak) {
            result.peak = value;
            result.peak_index = result.steps;
        }
        if (!result.stopping_time && value < start) result.stopping_time = result.steps;
    }
    return result;
}

std::vector<Natural> interesting_starts() {
    std::vector<Natural> starts;
    for (const std::uint64_t bits : {31, 32, 33, 61, 62, 63, 64, 65, 103, 126, 127, 128, 129, 130, 191, 192, 193, 400}) {
        for (int offset = -3; offset <= 3; ++offset)
            starts.push_back(offset < 0 ? (Natural(1) << bits) - (-offset) : (Natural(1) << bits) + offset);
    }
    // (2^64 - 1) / 3 and (2^128 - 1) / 3, where 3n + 1 just reaches the next word.
    for (const char* text : {"6148914691236517205", "113427455640312821154458202477256070485"}) {
        for (int offset = -2; offset <= 2; ++offset) starts.push_back(parse_start(text) + (offset + 2) - 2);
    }
    for (std::uint64_t digits = 18; digits < 420; digits += 23) starts.push_back(hailstone::random_start(digits, digits));
    return starts;
}

}  // namespace

TEST(Trajectory, KnownValues) {
    for (const known::Sequence& expected : known::sequences) {
        SCOPED_TRACE(expected.start);
        const Summary summary = summarize(parse_start(expected.start));
        EXPECT_EQ(summary.status, Status::complete);
        EXPECT_EQ(summary.steps, expected.steps);
        EXPECT_EQ(summary.odd_steps, expected.odd_steps);
        EXPECT_EQ(summary.even_steps, expected.steps - expected.odd_steps);
        const std::string peak = summary.peak.to_decimal();
        const std::string wanted = expected.peak;
        EXPECT_EQ(peak.size(), expected.peak_digits);
        const std::size_t gap = wanted.find("...");
        if (gap == std::string::npos) {
            EXPECT_EQ(peak, wanted);
        } else {
            EXPECT_EQ(peak.substr(0, gap), wanted.substr(0, gap));
            EXPECT_EQ(peak.substr(peak.size() - 12), wanted.substr(gap + 3));
        }
        expect_equal(walk(parse_start(expected.start)), summary);
    }
}

TEST(Trajectory, FirstSummariesInFull) {
    const Summary one = summarize(1);
    EXPECT_EQ(one.steps, 0U);
    EXPECT_EQ(one.peak, 1);
    EXPECT_FALSE(one.stopping_time.has_value());
    const Summary eight = summarize(8);
    EXPECT_EQ(eight.peak, 8);
    EXPECT_EQ(eight.peak_index, 0U);
    EXPECT_EQ(eight.stopping_time, std::uint64_t{1});
    const Summary twentyseven = summarize(27);
    EXPECT_EQ(twentyseven.peak_index, 77U);
    EXPECT_EQ(twentyseven.stopping_time, std::uint64_t{96});
    const Summary shortcut = summarize(27, Rule::shortcut);
    EXPECT_EQ(shortcut.steps, 70U);  // 111 less the 41 halvings that are merged
    EXPECT_EQ(shortcut.odd_steps, 41U);
    EXPECT_EQ(shortcut.even_steps, 29U);
    EXPECT_EQ(shortcut.peak, 4616);  // 9232 is never visited in this mode
}

TEST(Trajectory, WalkerVisitsTheSequence) {
    std::vector<std::string> values;
    Walker walker(6);
    do {
        EXPECT_EQ(walker.index(), values.size());
        values.push_back(walker.value().to_string());
    } while (walker.advance());
    EXPECT_EQ(values, (std::vector<std::string>{"6", "3", "10", "5", "16", "8", "4", "2", "1"}));
    EXPECT_FALSE(walker.advance());  // stays at the end
    EXPECT_EQ(walker.index(), 8U);

    std::vector<std::string> shortcut;
    Walker fast(6, Rule::shortcut);
    do shortcut.push_back(fast.value().to_string());
    while (fast.advance());
    EXPECT_EQ(shortcut, (std::vector<std::string>{"6", "3", "5", "8", "4", "2", "1"}));
}

TEST(Trajectory, SummaryWalkerAndDefinitionAgree) {
    for (const Rule rule : {Rule::standard, Rule::shortcut}) {
        for (std::uint64_t start = 1; start <= 3000; ++start) {
            SCOPED_TRACE(start);
            const Summary expected = by_definition(start, rule);
            expect_equal(summarize(start, rule), expected);
            expect_equal(walk(start, rule), expected);
            if (HasFailure()) return;
        }
        for (const Natural& start : interesting_starts()) {
            SCOPED_TRACE(start.to_decimal());
            const Summary expected = by_definition(start, rule);
            expect_equal(summarize(start, rule), expected);
            expect_equal(walk(start, rule), expected);
            if (HasFailure()) return;
        }
    }
}

TEST(Trajectory, Properties) {
    for (std::uint64_t digits = 1; digits <= 200; digits += 7) {
        const Natural n = hailstone::random_start(digits, 1000 + digits);
        const Summary summary = summarize(n);
        EXPECT_EQ(summarize(n << 1).steps, summary.steps + 1);
        EXPECT_EQ(summary.steps, summary.odd_steps + summary.even_steps);
        EXPECT_GE(summary.peak, n);
        // The peak is where the summary says it is.
        Walker walker(n);
        Natural previous = n;
        while (walker.index() < summary.peak_index) walker.advance();
        EXPECT_EQ(walker.value().to_natural(), summary.peak);
        while (walker.advance()) {
        }
        EXPECT_TRUE(walker.value().is_one());
    }
}

TEST(Trajectory, StepLimitExactAndExceededByOne) {
    for (const Rule rule : {Rule::standard, Rule::shortcut}) {
        for (const char* text : {"27", "18446744073709551615", "2^128-1", "2^200-1", "10^70+7"}) {
            const Natural start = parse_start(text);
            const std::uint64_t steps = summarize(start, rule).steps;
            Limits limits;
            limits.max_steps = steps;
            EXPECT_EQ(summarize(start, rule, limits).status, Status::complete) << text;
            limits.max_steps = steps - 1;
            const Summary cut = summarize(start, rule, limits);
            EXPECT_EQ(cut.status, Status::step_limit) << text;
            EXPECT_EQ(cut.steps, steps - 1);
            limits.max_steps = 0;  // no limit
            EXPECT_EQ(summarize(start, rule, limits).status, Status::complete) << text;
            // Every possible limit gives the same account as walking.
            for (limits.max_steps = 1; limits.max_steps <= steps; limits.max_steps += 1 + steps / 97) {
                SCOPED_TRACE(std::string(text) + ", limit " + std::to_string(limits.max_steps));
                expect_equal(summarize(start, rule, limits), walk(start, rule, limits));
            }
        }
    }
}

TEST(Trajectory, DigitLimitExactAndExceededByOne) {
    for (const Rule rule : {Rule::standard, Rule::shortcut}) {
        for (const char* text : {"27", "12327829503", "2^64-1", "2^128-1", "2^300-1", "2^700-1"}) {
            const Natural start = parse_start(text);
            const std::uint64_t digits = summarize(start, rule).peak.decimal_length();
            for (Limits limits{0, start.decimal_length(), nullptr}; limits.max_digits <= digits; ++limits.max_digits) {
                SCOPED_TRACE(std::string(text) + ", limit " + std::to_string(limits.max_digits));
                const Summary summary = summarize(start, rule, limits);
                EXPECT_EQ(summary.status, limits.max_digits < digits ? Status::digit_limit : Status::complete);
                EXPECT_LE(summary.peak.decimal_length(), limits.max_digits);
                expect_equal(summary, walk(start, rule, limits));
            }
        }
    }
}

TEST(Trajectory, RefusesStartsItCannotTreat) {
    for (const auto& run : {+[](const Natural& n, const Limits& l) { summarize(n, Rule::standard, l); },
                            +[](const Natural& n, const Limits& l) { Walker(n, Rule::standard, l); }}) {
        try {
            run(0, {});
            ADD_FAILURE();
        } catch (const hailstone::Error& error) {
            EXPECT_EQ(error.kind(), hailstone::ErrorKind::not_positive);
        }
        Limits limits;
        limits.max_digits = 3;
        EXPECT_NO_THROW(run(999, limits));
        try {
            run(1000, limits);
            ADD_FAILURE();
        } catch (const hailstone::Error& error) {
            EXPECT_EQ(error.kind(), hailstone::ErrorKind::too_long);
        }
    }
}

TEST(Trajectory, StopsOnRequest) {
    std::atomic<bool> stop{true};
    Limits limits;
    limits.stop = &stop;
    EXPECT_EQ(summarize(parse_start("2^1000-1"), Rule::standard, limits).status, Status::interrupted);
    Walker walker(27, Rule::standard, limits);
    EXPECT_FALSE(walker.advance());
    EXPECT_EQ(walker.status(), Status::interrupted);
}

TEST(Trajectory, ManyObjectsInManyThreads) {
    const Natural start = parse_start("2^500-1");
    std::vector<Summary> results(6);
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < results.size(); ++i)
        threads.emplace_back([&, i] { results[i] = i % 2 == 0 ? summarize(start) : walk(start); });
    for (std::thread& thread : threads) thread.join();
    for (const Summary& result : results) expect_equal(result, results[0]);
}
