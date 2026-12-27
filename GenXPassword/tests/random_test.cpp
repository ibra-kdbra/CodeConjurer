#include "random.h"
#include "test_sources.h"

#include <gtest/gtest.h>

using genx::BigUInt;
using genx::RandomError;
using genx::UniformSampler;

// Every possible byte is fed in once. A byte either gives a value or is refused (a source repeating only
// that byte then ends in RandomError). No bias means: every value comes from the same number of bytes.
TEST(UniformSampler, OneByteRangesAreExactlyUniform)
{
    for (std::uint32_t bound{ 1 }; bound <= 256; ++bound) {
        std::vector<int> hits(bound, 0);
        for (int byte{ 0 }; byte < 256; ++byte) {
            RepeatingSource source{ { static_cast<unsigned char>(byte) } };
            UniformSampler random{ source };
            try {
                const std::uint32_t value{ random.below(bound) };
                ASSERT_LT(value, bound);
                ++hits[value];
            } catch (const RandomError &) { }
        }
        ASSERT_GT(hits[0], 0) << "bound " << bound;
        for (std::uint32_t value{ 1 }; value < bound; ++value)
            ASSERT_EQ(hits[value], hits[0]) << "bound " << bound << ", value " << value;
    }
}

TEST(UniformSampler, TwoByteRangesAreExactlyUniform)
{
    for (const std::uint32_t bound: { 257U, 1000U, 7776U, 32769U, 65535U }) {
        std::vector<int> hits(bound, 0), bigHits(bound, 0);
        for (int pair{ 0 }; pair < 65536; ++pair) {
            const std::vector<unsigned char> bytes{ static_cast<unsigned char>(pair >> 8),
                                                    static_cast<unsigned char>(pair & 0xFF) };
            // Leaves out the slow refusals: with the unused high bits cut off, the value is known beforehand.
            std::uint32_t masked{ static_cast<std::uint32_t>(pair) };
            std::uint32_t mask{ 1 };
            while (mask < bound)
                mask <<= 1;
            masked &= mask - 1;
            if (masked >= bound)
                continue;
            RepeatingSource source{ bytes };
            UniformSampler random{ source };
            const std::uint32_t value{ random.below(bound) };
            ASSERT_LT(value, bound);
            ++hits[value];
            RepeatingSource again{ bytes };
            UniformSampler bigRandom{ again };
            const BigUInt big{ bigRandom.below(BigUInt{ bound }) };
            ASSERT_TRUE(big < BigUInt{ bound });
            ++bigHits[std::stoul(big.toDecimal())];
        }
        for (std::uint32_t value{ 1 }; value < bound; ++value) {
            ASSERT_EQ(hits[value], hits[0]) << "bound " << bound << ", value " << value;
            ASSERT_EQ(bigHits[value], bigHits[0]) << "bound " << bound << ", value " << value;
        }
        ASSERT_GT(hits[0], 0);
    }
}

// 93 degrees of freedom: mean 93, standard deviation 13.6. The limit is 10 standard deviations up.
constexpr double LIMIT_93{ 93.0 + 10.0 * 13.6 };

TEST(UniformSampler, PassesChiSquareWhereModuloFails)
{
    constexpr int DRAWS{ 940000 };
    std::vector<std::uint64_t> fair(94, 0), biased(94, 0);

    SeededSource source{ 20240917 };
    UniformSampler random{ source };
    for (int i{ 0 }; i < DRAWS; ++i)
        ++fair[random.below(94U)];
    EXPECT_LT(chiSquare(fair), LIMIT_93);
    EXPECT_GT(chiSquare(fair), 93.0 - 6.0 * 13.6) << "suspiciously even, is every value drawn independently?";

    // The usual shortcut, fed by the same generator: 256 % 94 = 68 values come up 3 times out of 256, the rest twice.
    SeededSource sameSource{ 20240917 };
    for (int i{ 0 }; i < DRAWS; ++i) {
        unsigned char byte{ 0 };
        sameSource.fill(&byte, 1);
        ++biased[byte % 94U];
    }
    EXPECT_GT(chiSquare(biased), 100.0 * LIMIT_93);
}

TEST(UniformSampler, BigRangesPassChiSquare)
{
    // 5 * 2^80, looked at in 40 equal slices of 2^77: 39 degrees of freedom, standard deviation 8.8.
    BigUInt bound{ 5 };
    for (int i{ 0 }; i < 8; ++i) {
        BigUInt next;
        next.addProduct(bound, 1024);
        bound = next;
    }
    BigUInt slice{ 8 };
    for (int i{ 0 }; i < 74; ++i) {
        BigUInt next;
        next.addProduct(slice, 2);
        slice = next;
    }
    std::vector<std::uint64_t> counts(40, 0);
    SeededSource source{ 7 };
    UniformSampler random{ source };
    for (int i{ 0 }; i < 40000; ++i) {
        BigUInt value{ random.below(bound) };
        ASSERT_TRUE(value < bound);
        std::size_t index{ 0 };
        for (; !(value < slice); ++index)
            value.subtract(slice);
        ++counts.at(index);
    }
    EXPECT_LT(chiSquare(counts), 39.0 + 10.0 * 8.8);
}

TEST(UniformSampler, RefusesEmptyRangeAndBrokenSource)
{
    SeededSource good{ 1 };
    UniformSampler random{ good };
    EXPECT_THROW(random.below(0U), std::invalid_argument);
    EXPECT_THROW(random.below(BigUInt{ 0 }), std::invalid_argument);

    // Stuck at 0xFF: must end in an error, not in an endless loop.
    RepeatingSource stuck{ { 0xFF } };
    UniformSampler never{ stuck };
    EXPECT_THROW(never.below(94U), RandomError);
    EXPECT_THROW(never.below(BigUInt{ 94 }), RandomError);

    FailingSource failing;
    UniformSampler broken{ failing };
    EXPECT_THROW(broken.below(94U), RandomError);
}

TEST(SystemRandom, FillsTheWholeBuffer)
{
    genx::SystemRandom random;
    random.fill(nullptr, 0);

    // A byte that stays 0 in 64 independent fills has probability 2^-512.
    std::vector<unsigned char> seen(1000, 0), block(1000, 0);
    for (int i{ 0 }; i < 64; ++i) {
        random.fill(block.data(), block.size());
        for (std::size_t j{ 0 }; j < block.size(); ++j)
            seen[j] |= block[j];
    }
    EXPECT_EQ(std::count(seen.begin(), seen.end(), 0), 0);

    std::vector<unsigned char> other(1000, 0);
    random.fill(other.data(), other.size());
    EXPECT_NE(block, other);
}

TEST(SecureWipe, ErasesExactlyTheGivenBytes)
{
    std::vector<unsigned char> data(100, 0xAA);
    genx::secureWipe(data.data() + 10, 80);
    genx::secureWipe(nullptr, 0);
    for (std::size_t i{ 0 }; i < data.size(); ++i)
        ASSERT_EQ(data[i], i >= 10 && i < 90? 0: 0xAA) << i;
}
