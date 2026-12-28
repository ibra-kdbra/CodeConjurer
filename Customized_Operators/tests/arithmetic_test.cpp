// Power, modulus, real division and power literals, compared with calculations in 128-bit integers.
#include <gtest/gtest.h>

#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <opword/arithmetic.hpp>
#include <opword/literals.hpp>

namespace {

using namespace opword::words;
using namespace opword::literals;

__extension__ typedef __int128 wide;

template <class T>
using limits = std::numeric_limits<T>;

// ---------------------------------------------------------------------------------------------------------------------
// Power

TEST(Power, Table)
{
    static_assert(3 /xx/ 4 == 81);
    static_assert(2 /xx/ 0.5 > 1.41421 && 2 /xx/ 0.5 < 1.41422);
    static_assert(-1 /xx/ -1 == -1);
    static_assert(2.0 /xx/ -1 == 0.5);
    static_assert(0 /xx/ 0 == 1);
    static_assert(0.0 /xx/ 0.0 == 1.0);
    static_assert(3LL /xx/ 20 == 3486784401);
    static_assert(short(300) /xx/ 2 == 90000);
    static_assert(10 /xx/ 9 == 1000000000);
    static_assert(46340 /xx/ 2 == 2147395600);
    EXPECT_DOUBLE_EQ(2 /xx/ 0.5, std::sqrt(2.0));
    EXPECT_THROW(static_cast<void>(2 /xx/ -1), std::domain_error);
    EXPECT_THROW(static_cast<void>(3 /xx/ 20), std::overflow_error);
    EXPECT_THROW(static_cast<void>(0 /xx/ -1), std::domain_error);
}

TEST(Power, TypesOfTheResult)
{
    static_assert(std::is_same_v<decltype(short(300) /xx/ 2), int>);
    static_assert(std::is_same_v<decltype(2 /xx/ 3LL), int>);
    static_assert(std::is_same_v<decltype(2LL /xx/ 3), long long>);
    static_assert(std::is_same_v<decltype(2U /xx/ 3), unsigned>);
    static_assert(std::is_same_v<decltype(true /xx/ 3), int>);
    static_assert(std::is_same_v<decltype(2 /xx/ 0.5), double>);
    static_assert(std::is_same_v<decltype(2 /xx/ 0.5F), decltype(std::pow(2, 0.5F))>);
    static_assert(std::is_same_v<decltype(2.0F /xx/ 0.5F), float>);
    static_assert(std::is_same_v<decltype(2.0F /xx/ 2), decltype(std::pow(2.0F, 2))>);
    static_assert(std::is_same_v<decltype(2.0L /xx/ 2), long double>);
}

TEST(Power, Units)
{
    for (int e = -7; e <= 7; ++e) {
        EXPECT_EQ(1 /xx/ e, 1);
        EXPECT_EQ(-1 /xx/ e, e % 2 == 0 ? 1 : -1);
    }
    EXPECT_EQ(1 /xx/ LLONG_MIN, 1);
    EXPECT_EQ(-1 /xx/ LLONG_MIN, 1);
    EXPECT_EQ(-1 /xx/ LLONG_MAX, -1);
    EXPECT_EQ(1U /xx/ -3, 1U);
    EXPECT_EQ(0 /xx/ ULLONG_MAX, 0);
    EXPECT_EQ(1 /xx/ ULLONG_MAX, 1);
}

TEST(Power, MessageNamesTheWayOut)
{
    try {
        static_cast<void>(2 /xx/ -1);
        FAIL();
    } catch (std::domain_error const& e) {
        EXPECT_NE(std::string(e.what()).find("floating point"), std::string::npos);
    }
}

template <class T>
void check_all_powers()
{
    using result_type = decltype(T(1) * T(1));
    for (int base = -40; base <= 40; ++base) {
        if (std::is_unsigned_v<T> && base < 0)
            continue;
        wide exact = 1;
        bool fits = true;
        for (int e = 0; e <= 70; ++e) {
            T const b = static_cast<T>(base);
            if (fits) {
                ASSERT_TRUE(static_cast<wide>(b /xx/ e) == exact) << base << " ^ " << e;
                exact *= base;
                fits = exact >= static_cast<wide>(limits<result_type>::min()) &&
                       exact <= static_cast<wide>(limits<result_type>::max());
            } else {
                ASSERT_THROW(static_cast<void>(b /xx/ e), std::overflow_error) << base << " ^ " << e;
            }
            if (base == 0 || base == 1 || base == -1)
                fits = true;
        }
    }
}

TEST(Power, AgreesWithWideIntegers)
{
    check_all_powers<signed char>();
    check_all_powers<unsigned short>();
    check_all_powers<int>();
    check_all_powers<unsigned>();
    check_all_powers<long long>();
    check_all_powers<unsigned long long>();
}

TEST(Power, LimitsOfTheTypes)
{
    EXPECT_EQ(INT_MAX /xx/ 1, INT_MAX);
    EXPECT_EQ(INT_MIN /xx/ 1, INT_MIN);
    EXPECT_EQ(-2 /xx/ 31, INT_MIN);
    EXPECT_EQ(-2LL /xx/ 63, LLONG_MIN);
    EXPECT_EQ(2ULL /xx/ 63, 1ULL << 63);
    EXPECT_THROW(static_cast<void>(2 /xx/ 31), std::overflow_error);
    EXPECT_THROW(static_cast<void>(46341 /xx/ 2), std::overflow_error);
    EXPECT_THROW(static_cast<void>(INT_MIN /xx/ 2), std::overflow_error);
    EXPECT_THROW(static_cast<void>(2ULL /xx/ 64), std::overflow_error);
    EXPECT_THROW(static_cast<void>(2 /xx/ ULLONG_MAX), std::overflow_error);
}

// The power that is used in constant expressions: compared with std::pow, which may be off by a little itself.
TEST(Power, ConstantExpressionsAgreeWithTheLibrary)
{
    static_assert(4.0 /xx/ 0.5 == 2.0);
    static_assert(10.0 /xx/ 22 == 1e22);
    static_assert(10.0L /xx/ 20 == 1e20L);
    static_assert(1.5F /xx/ 2.0F == 2.25F);
    static_assert(-2.0 /xx/ 3 == -8.0);
    static_assert(2.0 /xx/ -1074 == limits<double>::denorm_min());
    static_assert(2.0 /xx/ 1024 == limits<double>::infinity());
    static_assert(2.0F /xx/ 128.0F == limits<float>::infinity());

    using opword::detail::constant_power;
    double const special[] = {0.0, -0.0, 1.0, -1.0, 2.0, -2.0, 0.5, -0.5, 3.0, -3.0, 1.5, 1024.0, -1074.0,
                              limits<double>::infinity(), -limits<double>::infinity(), limits<double>::quiet_NaN(),
                              DBL_MAX, -DBL_MAX, DBL_MIN, limits<double>::denorm_min(), 1.0 + DBL_EPSILON,
                              1.0 - DBL_EPSILON / 2, 1e10, 1e10 + 1, 0x1p62, 0x1p80};
    auto const compare = [](double x, double y) {
        double const library = std::pow(x, y);
        double const own = constant_power(x, y);
        if (std::isnan(library)) {
            EXPECT_TRUE(std::isnan(own)) << x << " ^ " << y;
            return;
        }
        EXPECT_TRUE(own == library || own == std::nextafter(library, own)) << x << " ^ " << y << ": " << own;
        EXPECT_EQ(std::signbit(own), std::signbit(library)) << x << " ^ " << y;
    };
    for (double const x : special)
        for (double const y : special)
            compare(x, y);

    std::mt19937_64 random(20240501);
    std::uniform_real_distribution<double> fraction(0.5, 1.0);
    for (int i = 0; i < 3000; ++i) {
        double const x = std::ldexp(fraction(random), static_cast<int>(random() % 200) - 100);
        double const y = std::ldexp(fraction(random), static_cast<int>(random() % 16) - 6) * (random() % 2 ? 1 : -1);
        compare(x, y);
        compare(-x, std::floor(y));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Modulus

TEST(Modulus, Table)
{
    static_assert(17 /mod/ 5 == 2);
    static_assert(-17 /mod/ 5 == 3);
    static_assert(-7 /mod/ 10u == 3);
    static_assert(2000000000 /mod/ 2147483647 == 2000000000);
    static_assert(-1 /mod/ 2147483647 == 2147483646);
    static_assert(-5.5 /mod/ 2 == 0.5);
    static_assert(0.1 /mod/ 10.0 == 0.1);
    static_assert(0.3 /mod/ 1e17 == 0.3);
    static_assert(1e308 /mod/ 1.5e308 == 1e308);
    EXPECT_EQ(-5.5 /mod/ 2, 0.5);
    EXPECT_EQ(0.1 /mod/ 10.0, 0.1);
    EXPECT_EQ(0.3 /mod/ 1e17, 0.3);
    EXPECT_EQ(1e308 /mod/ 1.5e308, 1e308);
    EXPECT_THROW(static_cast<void>(5.0 /mod/ -3.0), std::domain_error);
    EXPECT_THROW(static_cast<void>(5.0 /mod/ 0.0), std::domain_error);
    EXPECT_THROW(static_cast<void>(5 /mod/ 0), std::domain_error);
    EXPECT_THROW(static_cast<void>(5 /mod/ -3), std::domain_error);
    EXPECT_THROW(static_cast<void>(5 /mod/ 0U), std::domain_error);
}

TEST(Modulus, ResultHasTheTypeOfTheRightSide)
{
    static_assert(std::is_same_v<decltype(1LL /mod/ 2), int>);
    static_assert(std::is_same_v<decltype(1 /mod/ 2U), unsigned>);
    static_assert(std::is_same_v<decltype(1 /mod/ short(2)), int>);
    static_assert(std::is_same_v<decltype(1 /mod/ 2ULL), unsigned long long>);
    static_assert(std::is_same_v<decltype(1.0F /mod/ 2.0F), float>);
    static_assert(std::is_same_v<decltype(1 /mod/ 2.0F), decltype(std::fmod(1, 2.0F))>);
}

template <class A, class B>
void check_modulus(A a, B b)
{
    if (b <= 0) {
        ASSERT_THROW(static_cast<void>(a /mod/ b), std::domain_error);
        return;
    }
    wide const modulus = static_cast<wide>(b);
    wide const expected = ((static_cast<wide>(a) % modulus) + modulus) % modulus;
    ASSERT_TRUE(static_cast<wide>(a /mod/ b) == expected)
        << std::to_string(a) << " /mod/ " << std::to_string(b) << " is " << std::to_string(a /mod/ b);
}

template <class T>
std::vector<T> interesting_values(std::mt19937_64& random)
{
    std::vector<T> values;
    for (int i = 0; i < 12; ++i) {
        values.push_back(static_cast<T>(limits<T>::max() - static_cast<T>(i)));
        values.push_back(static_cast<T>(limits<T>::min() + static_cast<T>(i)));
        values.push_back(static_cast<T>(limits<T>::max() / 2 + static_cast<T>(i) - 6));
    }
    for (int i = -12; i <= 12; ++i)
        values.push_back(static_cast<T>(i));
    for (int i = 0; i < 40; ++i)
        values.push_back(static_cast<T>(random() >> (random() % 64)));
    return values;
}

template <class A, class B>
void check_pair_of_types()
{
    std::mt19937_64 random(7);
    std::vector<A> const left = interesting_values<A>(random);
    std::vector<B> const right = interesting_values<B>(random);
    for (A const a : left)
        for (B const b : right)
            check_modulus(a, b);
}

template <class A>
void check_with_all_types()
{
    check_pair_of_types<A, signed char>();
    check_pair_of_types<A, unsigned char>();
    check_pair_of_types<A, short>();
    check_pair_of_types<A, unsigned short>();
    check_pair_of_types<A, int>();
    check_pair_of_types<A, unsigned>();
    check_pair_of_types<A, long long>();
    check_pair_of_types<A, unsigned long long>();
}

TEST(Modulus, AgreesWithWideIntegersForAllTypes)
{
    check_with_all_types<signed char>();
    check_with_all_types<unsigned char>();
    check_with_all_types<short>();
    check_with_all_types<unsigned short>();
    check_with_all_types<int>();
    check_with_all_types<unsigned>();
    check_with_all_types<long long>();
    check_with_all_types<unsigned long long>();
}

TEST(Modulus, AllPairsOfSmallIntegers)
{
    for (int a = -128; a <= 127; ++a)
        for (int b = -128; b <= 127; ++b)
            check_modulus(static_cast<signed char>(a), static_cast<signed char>(b));
}

TEST(Modulus, SpecialFloatingPointNumbers)
{
    double const infinity = limits<double>::infinity();
    double const nan = limits<double>::quiet_NaN();
    EXPECT_TRUE(std::isnan(nan /mod/ 2.0));
    EXPECT_TRUE(std::isnan(2.0 /mod/ nan));
    EXPECT_TRUE(std::isnan(infinity /mod/ 2.0));
    EXPECT_TRUE(std::isnan(-infinity /mod/ 2.0));
    EXPECT_EQ(3.5 /mod/ infinity, 3.5);
    EXPECT_EQ(0.0 /mod/ infinity, 0.0);
    EXPECT_EQ(-4.0 /mod/ 2.0, 0.0);
    EXPECT_FALSE(std::signbit(-4.0 /mod/ 2.0));
    EXPECT_EQ(-1e-20 /mod/ 1.0, 0.0);  // 1 - 1e-20 would be rounded to 1
    EXPECT_EQ(-1.0 /mod/ infinity, 0.0);
    EXPECT_THROW(static_cast<void>(1.0 /mod/ -infinity), std::domain_error);
    static_assert(-1e-20 /mod/ 1.0 == 0.0);
    static_assert(3.5 /mod/ limits<double>::infinity() == 3.5);
}

TEST(Modulus, FloatingPointAgreesWithTheLibraryInWiderPrecision)
{
    std::mt19937_64 random(99);
    std::uniform_real_distribution<double> fraction(0.5, 1.0);
    using opword::detail::exact_remainder;
    for (int i = 0; i < 20000; ++i) {
        double const a = std::ldexp(fraction(random), static_cast<int>(random() % 60) - 30);
        double const b = std::ldexp(fraction(random), static_cast<int>(random() % 60) - 30);
        long double const wide_rest = std::fmod(static_cast<long double>(a), static_cast<long double>(b));
        ASSERT_EQ(static_cast<long double>(a /mod/ b), wide_rest);
        ASSERT_EQ(static_cast<long double>(exact_remainder(a, b)), wide_rest);
        double const negative = -a /mod/ b;
        ASSERT_GE(negative, 0.0);
        ASSERT_LT(negative, b);
        double const from_above = b - static_cast<double>(wide_rest);
        ASSERT_EQ(negative, from_above == b ? 0.0 : from_above);
    }
    EXPECT_EQ(exact_remainder(DBL_MAX, limits<double>::denorm_min() * 3),
              std::fmod(DBL_MAX, limits<double>::denorm_min() * 3));
    EXPECT_EQ(exact_remainder(DBL_MAX, 3.0), std::fmod(DBL_MAX, 3.0));
    EXPECT_EQ(exact_remainder(limits<double>::denorm_min() * 7, limits<double>::denorm_min() * 2),
              limits<double>::denorm_min());
}

// ---------------------------------------------------------------------------------------------------------------------
// Real division

TEST(Over, RealDivision)
{
    static_assert(1 /over/ 4 == 0.25);
    static_assert(std::is_same_v<decltype(1 /over/ 4), double>);
    static_assert(std::is_same_v<decltype(1 /over_float/ 4), float>);
    static_assert(std::is_same_v<decltype(1 /over_long_double/ 4), long double>);
    EXPECT_EQ(1 /over/ 4, 0.25);
    EXPECT_EQ(1 /over_float/ 3, 1.0F / 3.0F);
    EXPECT_EQ(1 /over_long_double/ 3, 1.0L / 3.0L);
    EXPECT_EQ(LLONG_MAX /over/ -1, -9223372036854775808.0);
}

TEST(Over, DivisionByZero)
{
    double const infinity = limits<double>::infinity();
    int zero = 0;
    EXPECT_EQ(1 /over/ zero, infinity);
    EXPECT_EQ(-1 /over/ zero, -infinity);
    EXPECT_EQ(1 /over/ -0.0, -infinity);
    EXPECT_TRUE(std::isnan(0 /over/ zero));
    static_assert(1 /over/ 0 == limits<double>::infinity());
    static_assert(1 /over/ -0.0 == -limits<double>::infinity());
    static_assert((0 /over/ 0) != (0 /over/ 0));
}

// ---------------------------------------------------------------------------------------------------------------------
// Literals

TEST(PowerLiterals, ValuesAndTypes)
{
    static_assert(1000_pow2 == 1000000);
    static_assert(std::is_same_v<decltype(1000_pow2), int>);
    static_assert(5_pow0 == 1);
    static_assert(0_pow0 == 1);
    static_assert(0_pow5 == 0);
    static_assert(2_pow30 == 1073741824);
    static_assert(2_pow40ull == 1099511627776);
    static_assert(std::is_same_v<decltype(2_pow40ull), unsigned long long>);
    static_assert(2_pow63ull == 1ULL << 63);
    static_assert(2_pow62ll == 1LL << 62);
    static_assert(3_pow20ll == 3486784401);
    static_assert(1_pow63 == 1);
    static_assert(2_pow31u == 2147483648U);
    static_assert(std::is_same_v<decltype(2_pow31u), unsigned>);
    static_assert(std::is_same_v<decltype(2_pow3l), long>);
    static_assert(std::is_same_v<decltype(2_pow3ul), unsigned long>);
    static_assert(std::is_same_v<decltype(2_pow3ll), long long>);
    static_assert(5000000000_pow1 == 5000000000);
    static_assert(std::is_same_v<decltype(5000000000_pow1), decltype(5000000000)>);
    static_assert(5000000000_pow1u == 5000000000U);
    static_assert(std::is_same_v<decltype(5000000000_pow1u), decltype(5000000000U)>);
    static_assert(18446744073709551615_pow1ull == ULLONG_MAX);
}

TEST(PowerLiterals, OtherNotations)
{
    static_assert(0x10_pow2 == 256);
    static_assert(0XfF_pow2 == 255 * 255);
    static_assert(0b101_pow3 == 125);
    static_assert(010_pow2 == 64);
    static_assert(1'000_pow2 == 1000000);
    static_assert(0xFFFFFFFF_pow1 == 0xFFFFFFFF);
    static_assert(std::is_same_v<decltype(0xFFFFFFFF_pow1), decltype(0xFFFFFFFF)>);
    static_assert(std::is_same_v<decltype(0xFFFFFFFFFFFFFFFF_pow1), decltype(0xFFFFFFFFFFFFFFFF)>);
}

}  // namespace
