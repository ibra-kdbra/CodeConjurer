#include "hailstone/natural.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

#include "../src/wide.hpp"
#include "hailstone/decimal_value.hpp"

using hailstone::DecimalValue;
using hailstone::Error;
using hailstone::ErrorKind;
using hailstone::Natural;

namespace {

// Random numbers whose words are often 0, 1 or all ones, where carries and borrows go wrong first.
class Numbers {
public:
    explicit Numbers(unsigned seed) : engine_(seed) {}

    std::uint64_t word() {
        switch (engine_() % 6) {
            case 0: return 0;
            case 1: return 1;
            case 2: return UINT64_MAX;
            case 3: return std::uint64_t{1} << 63;
            default: return engine_();
        }
    }
    Natural number(std::size_t most_words) {
        std::vector<std::uint64_t> words(engine_() % (most_words + 1));
        for (std::uint64_t& w : words) w = word();
        return Natural::from_words(std::move(words));
    }
    std::uint64_t below(std::uint64_t bound) { return engine_() % bound; }

private:
    std::mt19937_64 engine_;
};

template <class Work>
void expect_error(ErrorKind kind, Work work) {
    try {
        work();
        ADD_FAILURE() << "no error was thrown";
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), kind) << error.what();
    }
}

}  // namespace

TEST(Natural, ZeroHasOneRepresentation) {
    const Natural zero;
    EXPECT_TRUE(zero.is_zero());
    EXPECT_TRUE(zero.is_even());
    EXPECT_FALSE(zero.is_one());
    EXPECT_EQ(zero.to_decimal(), "0");
    EXPECT_EQ(zero.to_hex(), "0");
    EXPECT_EQ(zero.bit_length(), 0U);
    EXPECT_EQ(zero.decimal_length(), 1U);
    for (const Natural& other :
         {Natural(0), Natural::from_decimal("000"), Natural::from_hex("0"), Natural::from_words({0, 0}), Natural(5) - 5,
          Natural(5) * Natural(0), Natural(1) >> 1, Natural::from_decimal("99999999999999999999") >> 200}) {
        EXPECT_EQ(other, zero);
        EXPECT_TRUE(other.words().empty());
    }
}

TEST(Natural, ReadsAndWritesDecimalAndHexadecimal) {
    EXPECT_EQ(Natural(27).to_decimal(), "27");
    EXPECT_EQ(Natural(UINT64_MAX).to_decimal(), "18446744073709551615");
    EXPECT_EQ(Natural::from_decimal("18446744073709551616").to_hex(), "10000000000000000");
    EXPECT_EQ(Natural::from_hex("FfFfFfFfFfFfFfFfF").to_decimal(), "295147905179352825855");
    EXPECT_EQ(Natural::from_decimal("0000000000000000000000000000000000000000000000012").to_decimal(), "12");
    EXPECT_EQ(Natural::from_hex("000000000000000000000000000000001a").to_hex(), "1a");
    // Groups of zeros in the middle must keep their width.
    const std::string spaced = "1000000000000000000000000000000000002000000000000000000000000000000000003";
    EXPECT_EQ(Natural::from_decimal(spaced).to_decimal(), spaced);
    Numbers numbers(1);
    for (int i = 0; i < 2000; ++i) {
        const Natural n = numbers.number(9);
        ASSERT_EQ(Natural::from_decimal(n.to_decimal()), n);
        ASSERT_EQ(Natural::from_hex(n.to_hex()), n);
    }
}

TEST(Natural, RefusesTextThatIsNotDigits) {
    for (const char* text : {"", " 1", "1 ", "-1", "+1", "1a", "1.0", "\xd9\xa3"})
        expect_error(ErrorKind::not_a_number, [&] { Natural::from_decimal(text); });
    for (const char* text : {"", "0x1", "g", "-1"})
        expect_error(ErrorKind::not_a_number, [&] { Natural::from_hex(text); });
}

TEST(Natural, HundredThousandDigitsSurviveTheRoundTrip) {
    std::string digits = "7";
    std::mt19937_64 engine(5);
    while (digits.size() < 100000) digits += static_cast<char>('0' + engine() % 10);
    const Natural n = Natural::from_decimal(digits);
    EXPECT_EQ(n.decimal_length(), 100000U);
    EXPECT_EQ(n.to_decimal(), digits);
}

TEST(Natural, ComparesExactlyWithMachineIntegers) {
    EXPECT_TRUE(Natural(999999999999999) == 999999999999999);
    EXPECT_TRUE(Natural::from_decimal("999999999999999") == 999999999999999);
    EXPECT_FALSE(Natural(999999999999999) == 999999999999998);
    EXPECT_TRUE(Natural(UINT64_MAX) == UINT64_MAX);
    EXPECT_TRUE(Natural(UINT64_MAX) > INT64_MAX);
    EXPECT_TRUE(Natural::from_decimal("18446744073709551616") > UINT64_MAX);
    EXPECT_TRUE(Natural::from_decimal("18446744073709551616") != 0);
    EXPECT_TRUE(Natural(0) < 1);
    EXPECT_TRUE(Natural(0) >= 0);
    // A negative number is smaller than every natural number, also when its bits look like 2^64 - 1.
    EXPECT_TRUE(Natural(UINT64_MAX) != -1);
    EXPECT_TRUE(Natural(0) > -1);
    EXPECT_TRUE(Natural(0) > INT64_MIN);
    EXPECT_FALSE(Natural(5) <= -5);
    EXPECT_TRUE(Natural(200) == static_cast<unsigned char>(200));
}

TEST(Natural, OrdersLikeTheUnderlyingValues) {
    const std::vector<Natural> ascending = {0, 1, 2, UINT64_MAX, Natural::from_words({0, 1}), Natural::from_words({1, 1}),
                                            Natural::from_words({0, 2}), Natural::from_words({UINT64_MAX, UINT64_MAX}),
                                            Natural::from_words({0, 0, 1})};
    for (std::size_t i = 0; i < ascending.size(); ++i) {
        for (std::size_t j = 0; j < ascending.size(); ++j) {
            EXPECT_EQ(ascending[i] < ascending[j], i < j);
            EXPECT_EQ(ascending[i] <= ascending[j], i <= j);
            EXPECT_EQ(ascending[i] == ascending[j], i == j);
            EXPECT_EQ(ascending[i] != ascending[j], i != j);
            EXPECT_EQ(ascending[i] >= ascending[j], i >= j);
            EXPECT_EQ(ascending[i] > ascending[j], i > j);
        }
    }
}

TEST(Natural, AdditionAndSubtractionUndoEachOther) {
    Numbers numbers(2);
    for (int i = 0; i < 20000; ++i) {
        const Natural a = numbers.number(5);
        const Natural b = numbers.number(5);
        const Natural sum = a + b;
        ASSERT_EQ(sum - b, a);
        ASSERT_EQ(sum - a, b);
        ASSERT_EQ(b + a, sum);
        ASSERT_GE(sum, a);
    }
    EXPECT_EQ((Natural::from_words({UINT64_MAX, UINT64_MAX}) + 1), Natural::from_words({0, 0, 1}));
    EXPECT_EQ((Natural::from_words({0, 0, 1}) - 1), Natural::from_words({UINT64_MAX, UINT64_MAX}));
}

TEST(Natural, ArithmeticWithItself) {
    Natural a = Natural::from_words({UINT64_MAX, UINT64_MAX, 7});
    const Natural twice = a << 1;
    a += a;
    EXPECT_EQ(a, twice);
    a -= a;
    EXPECT_TRUE(a.is_zero());
    Natural b = Natural::from_words({5, 6, 7});
    const Natural expected = (b >> 3) * Natural(9) + 4;
    b.assign_shifted_product(b, 3, 9, 4);
    EXPECT_EQ(b, expected);
}

TEST(Natural, MultiplicationAndDivisionByAWord) {
    Numbers numbers(3);
    for (int i = 0; i < 20000; ++i) {
        const Natural a = numbers.number(5);
        std::uint64_t word = numbers.word();
        if (word == 0) word = 10;
        Natural quotient = a;
        const std::uint64_t remainder = quotient.divide_by(word);
        ASSERT_LT(remainder, word);
        Natural back = quotient;
        back.multiply_by(word).add_word(remainder);
        ASSERT_EQ(back, a);
        ASSERT_EQ(quotient * Natural(word) + remainder, a);
    }
    EXPECT_TRUE(Natural(7).multiply_by(0).is_zero());
}

TEST(Natural, DistributesAndCommutes) {
    Numbers numbers(4);
    for (int i = 0; i < 3000; ++i) {
        const Natural a = numbers.number(5);
        const Natural b = numbers.number(6);
        const Natural c = numbers.number(4);
        ASSERT_EQ(a * b, b * a);
        ASSERT_EQ(a * (b + c), a * b + a * c);
    }
}

TEST(Natural, ShiftsEqualPowersOfTwo) {
    Numbers numbers(5);
    for (int i = 0; i < 3000; ++i) {
        const Natural a = numbers.number(4);
        const std::uint64_t bits = numbers.below(200);
        const Natural shifted = a << bits;
        ASSERT_EQ(shifted, a * Natural::power(2, bits));
        ASSERT_EQ(shifted >> bits, a);
        // Shifting right drops the low bits.
        Natural low = a - ((a >> (bits % 64)) << (bits % 64));
        ASSERT_LT(low, Natural(1) << (bits % 64));
        ASSERT_EQ(shifted.bit_length(), a.is_zero() ? 0 : a.bit_length() + bits);
    }
}

TEST(Natural, PowersMatchRepeatedMultiplication) {
    for (const std::uint64_t base : {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{2}, std::uint64_t{3},
                                     std::uint64_t{10}, std::uint64_t{1} << 40, UINT64_MAX}) {
        Natural product = 1;
        for (std::uint64_t exponent = 0; exponent < 60; ++exponent) {
            ASSERT_EQ(Natural::power(base, exponent), product) << base << "^" << exponent;
            product = product * Natural(base);
        }
    }
    const Natural wide = Natural::from_decimal("123456789012345678901234567890");
    EXPECT_EQ(Natural::power(wide, 5), wide * wide * wide * wide * wide);
    EXPECT_TRUE(Natural::power(1, UINT64_MAX).is_one());
}

TEST(Natural, DecimalLengthAroundPowersOfTen) {
    Natural power = 1;
    for (std::uint64_t digits = 1; digits < 700; ++digits) {
        ASSERT_EQ(power.decimal_length(), digits);
        const Natural next = power * Natural(10);
        ASSERT_EQ((next - 1).decimal_length(), digits);
        power = next;
    }
}

TEST(Natural, ReportsImpossibleOperations) {
    expect_error(ErrorKind::arithmetic, [] { Natural(4) - Natural(5); });
    expect_error(ErrorKind::arithmetic, [] { Natural(4) - Natural::from_words({0, 1}); });
    expect_error(ErrorKind::arithmetic, [] { Natural(4).divide_by(0); });
    expect_error(ErrorKind::arithmetic, [] { Natural(-1); });
    Natural unchanged = 4;
    expect_error(ErrorKind::arithmetic, [&] { unchanged -= 5; });
    EXPECT_EQ(unchanged, 4);
}

TEST(Natural, OperatorsLeaveTheirOperandsAlone) {
    const std::string before_a = "340282366920938463463374607431768211455";
    const std::string before_b = "18446744073709551615";
    Natural a = Natural::from_decimal(before_a);
    Natural b = Natural::from_decimal(before_b);
    (void)(a + b);
    (void)(a - b);
    (void)(a * b);
    (void)(a << 70);
    (void)(a >> 70);
    (void)(a < b);
    (void)(a == b);
    (void)a.to_decimal();
    (void)a.to_hex();
    EXPECT_EQ(a.to_decimal(), before_a);
    EXPECT_EQ(b.to_decimal(), before_b);
}

TEST(Natural, FitsIntoAWordOrNot) {
    EXPECT_EQ(Natural(0).to_u64(), std::uint64_t{0});
    EXPECT_EQ(Natural(UINT64_MAX).to_u64(), UINT64_MAX);
    EXPECT_FALSE((Natural(UINT64_MAX) + 1).to_u64().has_value());
}

TEST(WordDivider, AgreesWithTheCompiler) {
    std::mt19937_64 engine(6);
    const std::vector<std::uint64_t> special = {1, 2, 3, 10, 1000000000000000000U, 1ULL << 63, (1ULL << 63) + 1,
                                                UINT64_MAX - 1, UINT64_MAX};
    for (int i = 0; i < 200000; ++i) {
        const std::uint64_t divisor = i % 3 == 0 ? special[engine() % special.size()] : (engine() >> (engine() % 64)) | 1;
        const hailstone::detail::WordDivider divider(divisor);
        const std::uint64_t scaled = divisor << divider.shift();
        std::uint64_t high = i % 5 == 0 ? scaled - 1 : engine() % scaled;
        const std::uint64_t low = i % 7 == 0 ? UINT64_MAX : engine();
        const hailstone::detail::u128 dividend = (hailstone::detail::u128{high} << 64) | low;
        std::uint64_t remainder = high;
        ASSERT_EQ(divider.divide(remainder, low), static_cast<std::uint64_t>(dividend / scaled));
        ASSERT_EQ(remainder, static_cast<std::uint64_t>(dividend % scaled));
    }
}

TEST(DigitBounds, ContainTheExactCount) {
    for (std::uint64_t bits = 1; bits < 3000; ++bits) {
        const std::uint64_t smallest = (Natural(1) << (bits - 1)).to_decimal().size();
        const std::uint64_t largest = ((Natural(1) << bits) - 1).to_decimal().size();
        ASSERT_LE(hailstone::detail::min_digits(bits), smallest);
        ASSERT_GE(hailstone::detail::max_digits(bits), largest);
        ASSERT_LE(hailstone::detail::max_digits(bits) - hailstone::detail::min_digits(bits), 1U);
    }
}

TEST(DecimalValue, StepsMatchBinaryArithmetic) {
    Numbers numbers(7);
    for (int i = 0; i < 3000; ++i) {
        const Natural n = numbers.number(6) + 1;
        DecimalValue decimal(n);
        ASSERT_EQ(decimal.to_string(), n.to_decimal());
        ASSERT_EQ(decimal.to_natural(), n);
        ASSERT_EQ(decimal.is_even(), n.is_even());
        ASSERT_EQ(decimal.digit_count(), n.decimal_length());
        DecimalValue tripled = decimal;
        tripled.triple_and_add_one();
        ASSERT_EQ(tripled.to_natural(), n * Natural(3) + 1);
        DecimalValue halved = decimal;
        halved.halve();
        ASSERT_EQ(halved.to_natural(), n >> 1);
        ASSERT_GT(tripled.compare(decimal), 0);
        ASSERT_LT(halved.compare(decimal), 0);
        ASSERT_EQ(decimal.compare(DecimalValue(n)), 0);
    }
}

TEST(DecimalValue, GrowsAndShrinksAtGroupBorders) {
    DecimalValue value(Natural::from_decimal("999999999999999999"));  // 18 digits, one full group
    value.triple_and_add_one();
    EXPECT_EQ(value.to_string(), "2999999999999999998");
    value.halve();
    EXPECT_EQ(value.to_string(), "1499999999999999999");
    value.halve();
    EXPECT_EQ(value.to_string(), "749999999999999999");
    EXPECT_EQ(value.digit_count(), 18U);
}
