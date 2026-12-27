#include "hailstone/random_start.hpp"

#include <gtest/gtest.h>

#include <array>
#include <set>

using hailstone::Natural;
using hailstone::random_start;

TEST(SeededGenerator, FollowsThePublishedAlgorithm) {
    // Computed with an independent implementation in Python.
    hailstone::SeededGenerator generator(1234567);
    EXPECT_EQ(generator.next(), 6457827717110365317U);
    EXPECT_EQ(generator.next(), 3203168211198807973U);
    EXPECT_EQ(generator.next(), 9817491932198370423U);
    EXPECT_EQ(generator.next(), 4593380528125082431U);
}

TEST(SeededGenerator, ThrowsAwayWhatWouldFavourSmallResults) {
    // Nearly half of all draws are unusable for this bound. Computed in Python from the description in the README.
    hailstone::SeededGenerator generator(3);
    for (const std::uint64_t expected : {2092789425003139053U, 1344154044715485647U, 3992596847233833366U,
                                         2493001065868230072U, 9058503432725982842U, 8857471719570398452U})
        EXPECT_EQ(generator.below((std::uint64_t{1} << 63) + 1), expected);
}

TEST(RandomStart, IsTheNumberThatTheReadmeDescribes) {
    // Computed in the same way.
    EXPECT_EQ(random_start(1, 0).to_decimal(), "8");
    EXPECT_EQ(random_start(19, 2).to_decimal(), "5819372491320860226");
    EXPECT_EQ(random_start(40, 7).to_decimal(), "3487309689372594955804616101746815609346");
}

TEST(RandomStart, HasExactlyTheRequestedLength) {
    for (std::uint64_t digits = 1; digits <= 80; ++digits) {
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            const std::string text = random_start(digits, seed).to_decimal();
            ASSERT_EQ(text.size(), digits);
            ASSERT_NE(text[0], '0');
        }
    }
    EXPECT_EQ(random_start(5000, 1).decimal_length(), 5000U);
    EXPECT_THROW(random_start(0, 1), hailstone::Error);
}

TEST(RandomStart, SameSeedSameNumber) {
    EXPECT_EQ(random_start(40, 7), random_start(40, 7));
    EXPECT_NE(random_start(40, 7), random_start(40, 8));
}

TEST(RandomStart, EveryNumberIsEquallyLikely) {
    // 90000 draws from the 90 numbers with two digits: 1000 expected each, standard deviation about 31.
    std::array<int, 100> count{};
    for (std::uint64_t seed = 0; seed < 90000; ++seed) ++count[static_cast<std::size_t>(*random_start(2, seed).to_u64())];
    for (int n = 0; n < 10; ++n) EXPECT_EQ(count[static_cast<std::size_t>(n)], 0);
    for (int n = 10; n < 100; ++n) {
        EXPECT_GT(count[static_cast<std::size_t>(n)], 1000 - 160) << n;
        EXPECT_LT(count[static_cast<std::size_t>(n)], 1000 + 160) << n;
    }
    std::set<std::uint64_t> single;
    for (std::uint64_t seed = 0; seed < 500; ++seed) single.insert(*random_start(1, seed).to_u64());
    EXPECT_EQ(single, (std::set<std::uint64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9}));
}

TEST(SystemSeed, IsDifferentEachTime) {
    std::set<std::uint64_t> seeds;
    for (int i = 0; i < 20; ++i) seeds.insert(hailstone::system_seed());
    EXPECT_EQ(seeds.size(), 20U);
}
