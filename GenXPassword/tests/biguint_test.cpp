#include "biguint.h"

#include <cmath>

#include <gtest/gtest.h>

using genx::BigUInt;

namespace {

BigUInt powerOf(std::uint32_t base, int exponent)
{
    BigUInt result{ 1 };
    for (int i{ 0 }; i < exponent; ++i) {
        BigUInt next;
        next.addProduct(result, base);
        result = next;
    }
    return result;
}

} // namespace

// Expected values from Python integers.

TEST(BigUInt, MultipliesAndAddsAcrossLimbs)
{
    // (2^96 - 5) * 4294967291 + (2^70 + 3)
    BigUInt a{ powerOf(2, 96) };
    a.subtract(BigUInt{ 5 });
    BigUInt sum{ powerOf(2, 70) };
    sum.addProduct(BigUInt{ 3 }, 1);
    sum.addProduct(a, 4294967291U);
    EXPECT_EQ(sum.toDecimal(), "340282366524797652072644540159984926748");

    EXPECT_EQ(powerOf(3, 200).toDecimal(),
              "265613988875874769338781322035779626829233452653394495974574961739092490901302182994384699044001");
}

TEST(BigUInt, SubtractsWithBorrow)
{
    BigUInt a{ powerOf(2, 96) };
    a.subtract(BigUInt{ 5 });
    BigUInt b{ powerOf(2, 64) };
    b.addProduct(BigUInt{ 7 }, 1);
    a.subtract(b);
    EXPECT_EQ(a.toDecimal(), "79228162495817593519834398708");

    BigUInt c{ powerOf(2, 96) };
    c.subtract(powerOf(2, 96));
    EXPECT_TRUE(c.isZero());
    EXPECT_EQ(c.toDecimal(), "0");
    EXPECT_EQ(c.bitLength(), 0U);
}

TEST(BigUInt, ComparesByValue)
{
    EXPECT_TRUE(BigUInt{ 5 } < BigUInt{ 6 });
    EXPECT_FALSE(BigUInt{ 6 } < BigUInt{ 6 });
    EXPECT_TRUE(BigUInt{ 0xFFFFFFFFU } < BigUInt{ 0x100000000ULL });
    EXPECT_TRUE(BigUInt{ 0x1FFFFFFFFULL } < BigUInt{ 0x200000000ULL });
    EXPECT_TRUE(BigUInt{ 0 } < powerOf(2, 300));
    EXPECT_EQ(BigUInt::fromLimbs({ 7, 0, 0 }), BigUInt{ 7 });
}

TEST(BigUInt, KnowsItsLogarithm)
{
    EXPECT_DOUBLE_EQ(BigUInt{ 1 }.log2(), 0.0);
    EXPECT_DOUBLE_EQ(BigUInt{ 10 }.log2(), std::log2(10.0));
    EXPECT_DOUBLE_EQ(powerOf(2, 5000).log2(), 5000.0);
    EXPECT_EQ(powerOf(2, 5000).bitLength(), 5001U);
    EXPECT_DOUBLE_EQ(powerOf(3, 200).log2(), 316.99250014423126);
}
