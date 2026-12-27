#include "hailstone/scan.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <ctime>
#include <random>
#include <string>
#include <vector>

#include "../src/scan_tables.hpp"
#include "hailstone/number_text.hpp"
#include "known_values.hpp"

using hailstone::Limits;
using hailstone::Natural;
using hailstone::parse_start;
using hailstone::Rule;
using hailstone::ScanOptions;
using hailstone::ScanResult;
using hailstone::ScanRow;
using hailstone::Status;

namespace {

void expect_rows(const std::vector<ScanRow>& actual, const std::vector<ScanRow>& expected, const char* what) {
    ASSERT_EQ(actual.size(), expected.size()) << what;
    for (std::size_t i = 0; i < actual.size(); ++i) {
        ASSERT_EQ(actual[i].n, expected[i].n) << what << " row " << i;
        ASSERT_EQ(actual[i].steps, expected[i].steps) << what << " row " << i;
        ASSERT_EQ(actual[i].peak, expected[i].peak) << what << " row " << i;
    }
}

void expect_equal(const ScanResult& actual, const ScanResult& expected) {
    EXPECT_EQ(actual.status, expected.status);
    EXPECT_EQ(actual.finished, expected.finished);
    EXPECT_EQ(actual.total, expected.total);
    expect_rows(actual.steps_records, expected.steps_records, "steps records");
    expect_rows(actual.peak_records, expected.peak_records, "peak records");
    expect_rows(actual.top, expected.top, "top");
}

// The definition of a scan: one start after the other, without tables or threads.
ScanResult one_by_one(const Natural& from, const Natural& to, const ScanOptions& options) {
    ScanResult result;
    result.from = from;
    result.to = to;
    result.total = *(to - from + 1).to_u64();
    for (Natural n = from; n <= to; n += 1) {
        const hailstone::Summary summary = hailstone::summarize(n, options.rule, options.limits);
        if (summary.status != Status::complete) {
            result.status = summary.status;
            break;
        }
        ++result.finished;
        const ScanRow row{n, summary.steps, summary.peak};
        if (options.steps_records && (result.steps_records.empty() || row.steps > result.steps_records.back().steps))
            result.steps_records.push_back(row);
        if (options.peak_records && (result.peak_records.empty() || row.peak > result.peak_records.back().peak))
            result.peak_records.push_back(row);
        result.top.push_back(row);
    }
    std::stable_sort(result.top.begin(), result.top.end(),
                     [](const ScanRow& a, const ScanRow& b) { return a.steps > b.steps; });
    if (result.top.size() > options.top) result.top.resize(options.top);
    return result;
}

}  // namespace

TEST(ScanTables, SmallStartsStayFarBelow64Bits) {
    // The tables compute with 64 bits and store steps in 16; this is the proof for the largest table.
    std::uint64_t highest = 0;
    for (const std::uint64_t first : {1, 3}) {  // odd starts; an even one first falls
        for (std::uint64_t start = first; start < hailstone::detail::ScanTables::largest_table; start += 4) {
            hailstone::detail::u128 value = start;
            while (value >= start && value != 1) {
                value = (value & 1) ? 3 * value + 1 : value >> 1;
                ASSERT_EQ(hailstone::detail::high_word(value), 0U);
                highest = std::max(highest, hailstone::detail::low_word(value));
            }
        }
    }
    EXPECT_LT(highest, std::uint64_t{1} << 38);
    EXPECT_GT(highest, std::uint64_t{1} << 37);
}

TEST(ScanTables, StepsAreExactAndPeaksAreBounds) {
    std::mt19937_64 engine(11);
    for (const Rule rule : {Rule::standard, Rule::shortcut}) {
        for (const std::uint64_t starts : {std::uint64_t{10}, std::uint64_t{1} << 20, std::uint64_t{1} << 40}) {
            const hailstone::detail::ScanTables tables(rule, starts, std::size_t{1} << 20);
            EXPECT_LE(tables.bytes(), std::size_t{1} << 20);
            for (int i = 0; i < 4000; ++i) {
                hailstone::detail::u128 start = (hailstone::detail::u128{engine()} << 64) | engine();
                start >>= engine() % 128;
                if (start == 0) start = 1;
                const Natural n = Natural::from_words({hailstone::detail::low_word(start), hailstone::detail::high_word(start)});
                const auto estimate = tables.follow(start, UINT64_MAX);
                const hailstone::Summary exact = hailstone::summarize(n, rule);
                if (!estimate.known) {
                    // Only allowed when the numbers come close to the end of the machine type.
                    ASSERT_GT(exact.peak.bit_length(), 95U);
                    continue;
                }
                ASSERT_EQ(estimate.steps, exact.steps) << n.to_decimal();
                const Natural bound = Natural::from_words(
                    {hailstone::detail::low_word(estimate.peak_bound), hailstone::detail::high_word(estimate.peak_bound)});
                ASSERT_GE(bound, exact.peak) << n.to_decimal();
            }
        }
    }
}

TEST(Scan, KnownStepsRecordsUpToTenMillion) {
    ScanOptions options;
    options.peak_records = false;
    options.threads = 2;
    const ScanResult result = hailstone::scan(1, 10'000'000, options);
    EXPECT_EQ(result.status, Status::complete);
    EXPECT_EQ(result.finished, 10'000'000U);
    ASSERT_EQ(result.steps_records.size(), known::steps_records.size());
    for (std::size_t i = 0; i < known::steps_records.size(); ++i) {
        EXPECT_EQ(result.steps_records[i].n, known::steps_records[i].start);
        EXPECT_EQ(result.steps_records[i].steps, known::steps_records[i].value);
    }
    EXPECT_TRUE(result.peak_records.empty());
    EXPECT_TRUE(result.top.empty());
}

TEST(Scan, KnownPeakRecordsUpToOneMillion) {
    ScanOptions options;
    options.steps_records = false;
    const ScanResult result = hailstone::scan(1, 1'000'000, options);
    ASSERT_EQ(result.peak_records.size(), known::peak_records.size());
    for (std::size_t i = 0; i < known::peak_records.size(); ++i) {
        EXPECT_EQ(result.peak_records[i].n, known::peak_records[i].start);
        EXPECT_EQ(result.peak_records[i].peak, known::peak_records[i].value);
    }
}

TEST(Scan, EqualsLookingAtOneStartAfterTheOther) {
    const struct {
        Natural from;
        std::uint64_t count;
    } ranges[] = {
        {1, 1},
        {1, 2},
        {1, 3000},
        {27, 1},
        {5000, 7000},
        {99990, 40000},                                   // more than one chunk
        {Natural(1) << 40, 1500},
        {(Natural(1) << 50) - 700, 1500},
        {Natural(UINT64_MAX) - 500, 1000},                // crosses 2^64
        {parse_start("6148914691236517205") - 200, 400},  // 3n + 1 reaches 2^64
        {(Natural(1) << 100) + 1, 300},
        {(Natural(1) << 128) - 150, 300},                 // crosses 2^128
        {parse_start("10^60"), 200},
        {parse_start("2^4100"), 3},
    };
    std::mt19937_64 engine(12);
    for (const auto& range : ranges) {
        for (const Rule rule : {Rule::standard, Rule::shortcut}) {
            ScanOptions options;
            options.rule = rule;
            options.top = 1 + engine() % 40;
            const Natural to = range.from + (range.count - 1);
            SCOPED_TRACE(range.from.to_decimal() + " + " + std::to_string(range.count) + ", " + hailstone::rule_name(rule));
            const ScanResult expected = one_by_one(range.from, to, options);
            for (const unsigned threads : {1U, 2U, 4U, 7U}) {
                options.threads = threads;
                expect_equal(hailstone::scan(range.from, to, options), expected);
            }
            if (HasFailure()) return;
        }
    }
}

TEST(Scan, OptionsSelectWhatIsCollected) {
    ScanOptions options;
    options.top = 10'000;  // more than there are starts
    const ScanResult all = hailstone::scan(1, 500, options);
    EXPECT_EQ(all.top.size(), 500U);
    expect_equal(all, one_by_one(1, 500, options));
    options.steps_records = options.peak_records = false;
    options.top = 0;
    const ScanResult nothing = hailstone::scan(1, 200'000, options);
    EXPECT_EQ(nothing.finished, 200'000U);
    EXPECT_TRUE(nothing.steps_records.empty() && nothing.peak_records.empty() && nothing.top.empty());
}

TEST(Scan, SmallTableLimitGivesTheSameResult) {
    ScanOptions options;
    options.top = 100;
    const ScanResult expected = hailstone::scan(1, 300'000, options);
    options.table_bytes = std::size_t{1} << 20;
    expect_equal(hailstone::scan(1, 300'000, options), expected);
}

TEST(Scan, SplitRangesJoinToTheWhole) {
    std::mt19937_64 engine(13);
    ScanOptions options;
    options.top = 25;
    const ScanResult whole = hailstone::scan(1, 200'000, options);
    for (int round = 0; round < 5; ++round) {
        const std::uint64_t cut = 1 + engine() % 199'999;
        const ScanResult left = hailstone::scan(1, cut, options);
        const ScanResult right = hailstone::scan(cut + 1, 200'000, options);
        ScanResult joined = left;
        for (const ScanRow& row : right.steps_records) {
            if (row.steps > joined.steps_records.back().steps) joined.steps_records.push_back(row);
        }
        for (const ScanRow& row : right.peak_records) {
            if (row.peak > joined.peak_records.back().peak) joined.peak_records.push_back(row);
        }
        joined.top.insert(joined.top.end(), right.top.begin(), right.top.end());
        std::stable_sort(joined.top.begin(), joined.top.end(),
                         [](const ScanRow& a, const ScanRow& b) { return a.steps > b.steps; });
        joined.top.resize(25);
        joined.finished += right.finished;
        joined.total += right.total;
        SCOPED_TRACE(cut);
        expect_equal(joined, whole);
    }
}

TEST(Scan, ALimitEndsTheScanAtTheFirstStartThatHitsIt) {
    ScanOptions options;
    options.top = 5;
    options.limits.max_steps = 111;  // 27 needs exactly 111, 54 needs 112
    for (const unsigned threads : {1U, 3U}) {
        options.threads = threads;
        const ScanResult result = hailstone::scan(1, 500'000, options);
        EXPECT_EQ(result.status, Status::step_limit);
        EXPECT_EQ(result.finished, 53U);
        EXPECT_EQ(result.total, 500'000U);
        EXPECT_EQ(result.steps_records.back().n, 27);
        ScanOptions free = options;
        free.limits = {};
        const ScanResult part = hailstone::scan(1, 53, free);
        expect_rows(result.steps_records, part.steps_records, "steps records");
        expect_rows(result.peak_records, part.peak_records, "peak records");
        expect_rows(result.top, part.top, "top");
    }
    options.limits = {};
    options.limits.max_digits = 6;  // 703 climbs to 250504, 1819 to 1276936
    const ScanResult result = hailstone::scan(1, 500'000, options);
    EXPECT_EQ(result.status, Status::digit_limit);
    EXPECT_EQ(result.finished, 1818U);
    expect_equal(result, one_by_one(1, 500'000, options));

    options.limits.max_digits = 0;
    options.limits.max_steps = 1;
    const ScanResult none = hailstone::scan(3, 10, options);
    EXPECT_EQ(none.finished, 0U);
    EXPECT_TRUE(none.steps_records.empty() && none.peak_records.empty() && none.top.empty());
}

TEST(Scan, AStopRequestLeavesAFinishedPartFromTheBeginning) {
    for (const unsigned threads : {1U, 4U}) {
        std::atomic<bool> stop{false};
        ScanOptions options;
        options.threads = threads;
        options.top = 10;
        options.limits.stop = &stop;
        options.on_progress = [&](std::uint64_t finished, std::uint64_t) {
            if (finished >= 200'000) stop = true;
        };
        const ScanResult result = hailstone::scan(1, parse_start("10^18"), options);
        EXPECT_EQ(result.status, Status::interrupted);
        ASSERT_GE(result.finished, 200'000U);
        ASSERT_LT(result.finished, 100'000'000U);
        ScanOptions free;
        free.top = 10;
        const ScanResult part = hailstone::scan(1, result.finished, free);
        expect_rows(result.steps_records, part.steps_records, "steps records");
        expect_rows(result.peak_records, part.peak_records, "peak records");
        expect_rows(result.top, part.top, "top");
    }
}

TEST(Scan, LongTopListsWithManyThreads) {
    // Many chunks begin before the first one is finished. Collecting their lists must not take much longer than looking
    // at every start does.
    constexpr std::uint64_t last = 2'000'000;
    ScanOptions options;
    options.top = hailstone::max_scan_top;
    const auto scan_with = [&](unsigned threads) {
        options.threads = threads;
        return hailstone::scan(1, last, options);
    };
    const auto processor_seconds = [](const auto& action) {
        const std::clock_t begin = std::clock();
        action();
        return static_cast<double>(std::clock() - begin) / CLOCKS_PER_SEC;
    };
    std::uint64_t steps = 0;
    const double looking = processor_seconds([&] {
        for (std::uint64_t n = 1; n <= last; ++n) steps += hailstone::summarize(n).steps;
    });
    EXPECT_GT(steps, last);
    ScanResult many;
    const double scanning = processor_seconds([&] { many = scan_with(64); });
    EXPECT_LT(scanning, 8 * looking);
    RecordProperty("ratio", std::to_string(scanning / looking));
    ScanResult one = scan_with(1);
    expect_equal(many, one);

    // The scan ends at 837799, which needs 524 steps. Lists of later chunks, finished or not, must leave no trace.
    options.limits.max_steps = 523;
    one = scan_with(1);
    many = scan_with(64);
    EXPECT_EQ(one.finished, 837'798U);
    expect_equal(many, one);
}

TEST(Scan, ProgressNeverGoesBackAndEndsAtTheTotal) {
    ScanOptions options;
    options.threads = 4;
    std::uint64_t last = 0;
    options.on_progress = [&](std::uint64_t finished, std::uint64_t total) {
        EXPECT_EQ(total, 1'000'000U);
        EXPECT_GT(finished, last);
        last = finished;
    };
    hailstone::scan(1, 1'000'000, options);
    EXPECT_EQ(last, 1'000'000U);
}

TEST(Scan, AnExceptionFromTheCallbackReachesTheCaller) {
    for (const unsigned threads : {1U, 4U}) {
        ScanOptions options;
        options.threads = threads;
        options.on_progress = [](std::uint64_t, std::uint64_t) { throw std::runtime_error("enough"); };
        EXPECT_THROW(hailstone::scan(1, 1'000'000, options), std::runtime_error);
    }
}

TEST(Scan, RefusesImpossibleRequests) {
    const auto kind_of = [](const Natural& from, const Natural& to, const ScanOptions& options) {
        try {
            hailstone::scan(from, to, options);
        } catch (const hailstone::Error& error) {
            return static_cast<int>(error.kind());
        }
        return -1;
    };
    const int out_of_range = static_cast<int>(hailstone::ErrorKind::out_of_range);
    EXPECT_EQ(kind_of(0, 5, {}), static_cast<int>(hailstone::ErrorKind::not_positive));
    EXPECT_EQ(kind_of(6, 5, {}), out_of_range);
    EXPECT_EQ(kind_of(1, Natural(1) << 63, {}), out_of_range);
    ScanOptions options;
    options.threads = 257;
    EXPECT_EQ(kind_of(1, 5, options), out_of_range);
    options = {};
    options.top = 10'001;
    EXPECT_EQ(kind_of(1, 5, options), out_of_range);
    options = {};
    options.table_bytes = 1000;
    EXPECT_EQ(kind_of(1, 5, options), out_of_range);
    options = {};
    options.limits.max_digits = 2;
    EXPECT_EQ(kind_of(1, 100, options), static_cast<int>(hailstone::ErrorKind::too_long));
}
