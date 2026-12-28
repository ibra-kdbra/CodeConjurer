#include "kfs/random.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace kfs;

namespace {

constexpr Stream all_streams[] = {Stream::gps_noise, Stream::gps_faults, Stream::gyro,
                                  Stream::scanner,   Stream::beacon_map, Stream::start_error};

std::vector<double> normals(std::uint64_t seed, Stream stream, int count) {
    Random random(seed, stream);
    std::vector<double> numbers;
    for (int i = 0; i < count; ++i) numbers.push_back(random.normal());
    return numbers;
}

double correlation(const std::vector<double>& a, const std::vector<double>& b) {
    double ab = 0, aa = 0, bb = 0, sum_a = 0, sum_b = 0;
    const double n = static_cast<double>(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        sum_a += a[i];
        sum_b += b[i];
        ab += a[i] * b[i];
        aa += a[i] * a[i];
        bb += b[i] * b[i];
    }
    return (ab - sum_a * sum_b / n) / std::sqrt((aa - sum_a * sum_a / n) * (bb - sum_b * sum_b / n));
}

// The expected numbers come from tests/reference/reference_values.py.
TEST(Random, MatchesTheReferenceImplementation) {
    Random random(42, Stream::gyro);
    for (const std::uint64_t expected :
         {5644283924942595004u, 15445046431580696038u, 6452704727063457876u, 17042314809174100015u}) {
        EXPECT_EQ(random.bits(), expected);
    }
    Random last_seed(UINT64_MAX, Stream::gps_noise);
    EXPECT_EQ(last_seed.bits(), 18159682518515982810u);
    EXPECT_EQ(last_seed.bits(), 5274705146620883111u);
    Random normal(7, Stream::gps_faults);
    for (const double expected : {-1.0535380799625815, -0.7524220590008992, 0.47637562276097206, -1.3489754577722013,
                                  -0.0017095977983301136, -0.16154936263640057}) {
        EXPECT_NEAR(normal.normal(), expected, 1e-14);
    }
}

TEST(Random, StreamsOfOneSeedAreNotCorrelated) {
    std::vector<std::vector<double>> numbers;
    for (const Stream stream : all_streams) numbers.push_back(normals(1, stream, 10'000));
    for (const Stream stream : all_streams) numbers.push_back(normals(2, stream, 10'000));  // nor those of the next seed
    for (std::size_t a = 0; a < numbers.size(); ++a) {
        for (std::size_t b = a + 1; b < numbers.size(); ++b) {
            EXPECT_LT(std::abs(correlation(numbers[a], numbers[b])), 0.04) << a << " and " << b;
            EXPECT_NE(numbers[a].front(), numbers[b].front());
        }
    }
}

TEST(Random, NormalNumbersFollowTheNormalDistribution) {
    std::vector<double> numbers = normals(3, Stream::scanner, 100'000);
    std::sort(numbers.begin(), numbers.end());
    // Kolmogorov-Smirnov test; 1.95 / sqrt(n) is exceeded by chance once in a thousand times.
    double largest = 0.0;
    const double n = static_cast<double>(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const double expected = 0.5 * std::erfc(-numbers[i] / std::sqrt(2.0));
        largest = std::max({largest, std::abs(static_cast<double>(i + 1) / n - expected),
                            std::abs(static_cast<double>(i) / n - expected)});
    }
    EXPECT_LT(largest, 1.95 / std::sqrt(n));
}

TEST(Random, UniformNumbersStayInTheirRange) {
    Random random(5, Stream::beacon_map);
    double sum = 0.0;
    for (int i = 0; i < 100'000; ++i) {
        const double u = random.uniform();
        ASSERT_GE(u, 0.0);
        ASSERT_LT(u, 1.0);
        sum += u;
        const double x = random.between(-3.0, 5.0);
        ASSERT_GE(x, -3.0);
        ASSERT_LE(x, 5.0);
    }
    EXPECT_NEAR(sum / 100'000, 0.5, 0.004);
}

TEST(Random, BelowGivesEveryNumberEquallyOften) {
    Random random(5, Stream::scanner);
    std::vector<int> counts(7);
    for (int i = 0; i < 70'000; ++i) ++counts.at(random.below(7));
    for (const int count : counts) EXPECT_NEAR(count, 10'000, 400);
    EXPECT_EQ(random.below(1), 0u);
}

TEST(Random, PoissonHasTheRightMeanAndVariance) {
    Random random(9, Stream::scanner);
    double sum = 0.0, squares = 0.0;
    for (int i = 0; i < 100'000; ++i) {
        const double k = random.poisson(0.7);
        sum += k;
        squares += k * k;
    }
    const double mean = sum / 100'000;
    EXPECT_NEAR(mean, 0.7, 0.01);
    EXPECT_NEAR(squares / 100'000 - mean * mean, 0.7, 0.015);
    EXPECT_EQ(random.poisson(0.0), 0);
}

TEST(Random, OwnLogarithmIsAccurate) {
    for (double x = 1e-300; x < 1e300; x *= 1.37) {
        EXPECT_NEAR(natural_log(x), std::log(x), 4e-16 * std::max(1.0, std::abs(std::log(x)))) << x;
    }
    EXPECT_EQ(natural_log(1.0), 0.0);
}

}  // namespace
