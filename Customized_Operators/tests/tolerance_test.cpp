// near and far
#include <gtest/gtest.h>

#include <array>
#include <cfloat>
#include <climits>
#include <cmath>
#include <complex>
#include <filesystem>
#include <limits>
#include <list>
#include <random>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include <opword/tolerance.hpp>

namespace {

using namespace opword::words;

double const infinity = std::numeric_limits<double>::infinity();
double const nan = std::numeric_limits<double>::quiet_NaN();
double const smallest = std::numeric_limits<double>::denorm_min();

TEST(Tolerance, Table)
{
    static_assert(2.0 / 3.0 <near> 0.666666);
    static_assert(-4.21 <near> -4.21);
    static_assert(!(4.21 <near> -4.21));
    static_assert(10.0 <near(0.1)> 10.9);
    static_assert(!(10.0 <near(0.05)> 10.9));
    static_assert(!(1000.0 <near> 1.0));
    double third = 2.0 / 3.0, limit = 0.666666, ten = 10.0, more = 10.9;
    EXPECT_TRUE(third <near> limit);
    EXPECT_TRUE(ten <near(0.1)> more);
    EXPECT_FALSE(ten <near(0.05)> more);
    EXPECT_FALSE(1000.0 <near> 1.0);
}

TEST(Tolerance, Synonyms)
{
    static_assert(1000 <approx> 1001 && 1000 <~is> 1001);
    static_assert(1000 <far> 1002 && 1000 <not_approx> 1002 && 1000 <!~is> 1002 && 1000 <~is_not> 1002);
    static_assert(1000 <!near> 1002 && 1000 <!far> 1001);
    static_assert(10.0 <(~is)(0.1)> 10.9);
    static_assert(10.0 <far(0.05)> 10.9);
    static_assert(10.0 <!near(0.05)> 10.9);
    static_assert(std::is_same_v<decltype(~is), std::remove_const_t<decltype(near)>>);
    static_assert(std::is_same_v<decltype(!~is), std::remove_const_t<decltype(far)>>);
}

TEST(Tolerance, ComparisonWithZero)
{
    EXPECT_TRUE(0.0005 <near> 0.0);
    EXPECT_TRUE(0.0 <near> 0.0005);
    EXPECT_TRUE(0.0 <near> 0.001);
    EXPECT_FALSE(0.0 <near> 0.0011);
    EXPECT_FALSE(-0.0011 <near> 0.0);
    EXPECT_TRUE(0.0 <near> -0.0);
    EXPECT_TRUE(0.05 <near(0.1)> 0.0);
    EXPECT_FALSE(0.05 <near(0.1, 0.0)> 0.0);  // the rule of math.isclose has no exception for 0
    EXPECT_TRUE(0.05 <near(0.0, 0.1)> 0.0);
    EXPECT_FALSE(0.0005 <near> 0.0001);  // only a comparison with 0 itself uses the absolute margin
}

TEST(Tolerance, RelativeAndAbsoluteMargin)
{
    static_assert(100.0 <near(0.0, 1.0)> 101.0);
    static_assert(!(100.0 <near(0.0, 0.5)> 101.0));
    static_assert(100.0 <near(0.01, 0.5)> 101.0);
    static_assert(1 <near(0)> 1 && !(1 <near(0)> 2));
    static_assert(1 <near(0, 1)> 2 && !(1 <near(0, 1)> 3));
    EXPECT_TRUE(1.0 <near(1.0)> 1e300);
    EXPECT_TRUE(-1.0 <near(2.0)> 1.0);
    EXPECT_FALSE(-1.0 <near(1.9)> 1.0);
}

TEST(Tolerance, WrongMargins)
{
    EXPECT_THROW(static_cast<void>(1.0 <near(-0.1)> 1.0), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(1.0 <near(nan)> 1.0), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(1.0 <near(infinity)> 1.0), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(1.0 <far(0.1, -1)> 1.0), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(1.0 <near(0.1, infinity)> 1.0), std::invalid_argument);
    EXPECT_NO_THROW(static_cast<void>(1.0 <near(0.0, 0.0)> 1.0));
}

TEST(Tolerance, SpecialNumbers)
{
    EXPECT_TRUE(infinity <near> infinity);
    EXPECT_TRUE(-infinity <near> -infinity);
    EXPECT_FALSE(infinity <near> -infinity);
    EXPECT_FALSE(infinity <near(5.0, 1e300)> DBL_MAX);
    EXPECT_FALSE(1 <near(5.0, 1e300)> infinity);
    EXPECT_FALSE(nan <near> nan);
    EXPECT_FALSE(nan <near(5.0, 1e300)> 0.0);
    EXPECT_TRUE(nan <far> nan);
    EXPECT_TRUE(infinity <far> 1);
    static_assert(!(std::numeric_limits<double>::infinity() <near> 1.0));
    static_assert(!(std::numeric_limits<double>::quiet_NaN() <near> 1.0));
}

TEST(Tolerance, LargestAndSmallestNumbers)
{
    static_assert(1.7e308 <near> 1.7001e308);
    static_assert(!(1.7e308 <near> -1.7e308));
    EXPECT_TRUE(1.7e308 <near> 1.7001e308);
    EXPECT_FALSE(1.7e308 <near(1.5)> -1.7e308);
    EXPECT_FALSE(DBL_MAX <near(1.9)> -DBL_MAX);
    EXPECT_TRUE(DBL_MAX <near(2.0)> -DBL_MAX);
    EXPECT_FALSE(DBL_MAX <near(0.0, DBL_MAX)> -DBL_MAX);
    EXPECT_TRUE(DBL_MAX <near(0.0, DBL_MAX)> 0.0);

    // In multiples of the smallest number: 10 and 11 differ by 9.09 % of the larger one.
    EXPECT_FALSE(10 * smallest <near(0.09)> 11 * smallest);
    EXPECT_TRUE(10 * smallest <near(0.091)> 11 * smallest);
    EXPECT_FALSE(1 * smallest <near(0.3)> 2 * smallest);  // 0.3 * 2 would be rounded up to 1
    EXPECT_TRUE(1 * smallest <near(0.5)> 2 * smallest);
    EXPECT_TRUE(smallest <near> 0.0);
    EXPECT_FALSE(smallest <near(0.0, 0.0)> 0.0);
    EXPECT_TRUE(smallest <near(0.0, smallest)> 0.0);
    EXPECT_FALSE(3 * smallest <near(0.0, smallest)> smallest);
    EXPECT_TRUE(3 * smallest <near(0.0, 2 * smallest)> smallest);
    EXPECT_TRUE(3 * smallest <near(0.0, 5.0)> smallest);
}

TEST(Tolerance, IntegersKeepAllDigits)
{
    static_assert(!(9007199254740993 <near(0)> 9007199254740992));
    static_assert(!(9007199254740993 <near(0)> 9007199254740992.0));
    EXPECT_FALSE(LLONG_MAX <near(0)> LLONG_MAX - 1);
    EXPECT_TRUE(LLONG_MAX <near(0, 1)> LLONG_MAX - 1);
    EXPECT_FALSE(LLONG_MAX <near(0, 1)> LLONG_MAX - 2);
    EXPECT_FALSE(ULLONG_MAX <near(0, 1)> ULLONG_MAX - 2);
    EXPECT_TRUE(ULLONG_MAX <near(0, 2)> ULLONG_MAX - 2);
    EXPECT_FALSE(LLONG_MIN <near> LLONG_MAX);
    EXPECT_FALSE(LLONG_MIN <near(1)> ULLONG_MAX);
    EXPECT_FALSE(LLONG_MIN <near(1.5)> ULLONG_MAX);  // 27670116110564327423 against 27670116110564327422.5
    EXPECT_TRUE(LLONG_MIN <near(1.500001)> ULLONG_MAX);
    EXPECT_TRUE(ULLONG_MAX <near(1, 0)> 0);
    EXPECT_FALSE(ULLONG_MAX <near(1, 0)> -1);
    EXPECT_TRUE(ULLONG_MAX <near> ULLONG_MAX - 18446744073709551);
    EXPECT_FALSE(ULLONG_MAX <near> ULLONG_MAX - 18446744073709552 - 1);
    EXPECT_FALSE(-1 <near> 4294967295u);
    EXPECT_FALSE(9007199254740993 <near(0)> 9007199254740992.0);
    EXPECT_FALSE(LLONG_MAX <near(0)> 9223372036854775808.0);
    EXPECT_TRUE(LLONG_MAX <near(0, 1)> 9223372036854775808.0);
    EXPECT_FALSE(LLONG_MAX <near> 1e300);
    EXPECT_FALSE(LLONG_MAX <near> infinity);
    EXPECT_TRUE(10 <near(0.3)> 7);
    EXPECT_TRUE('a' <near(0.02)> 'b');
}

TEST(Tolerance, TypesAndMixtures)
{
    EXPECT_TRUE(1.0F <near> 1.0005F);
    EXPECT_TRUE(1 <near> 1.0005L);
    EXPECT_TRUE(0.1F <near> 0.1);
    EXPECT_FALSE(0.1F <near(1e-9)> 0.1);  // calculated in double
    EXPECT_TRUE(0.1F <near(1e-6)> 0.1);
    EXPECT_FALSE(1.0L + LDBL_EPSILON <near(LDBL_EPSILON / 4)> 1.0L);
    EXPECT_TRUE(FLT_MAX <near> FLT_MAX);
    EXPECT_TRUE(3 <near> 3U);
}

TEST(Tolerance, IsSymmetric)
{
    std::mt19937_64 random(3);
    std::uniform_real_distribution<double> number(-2.0, 2.0);
    std::uniform_real_distribution<double> margin(0.0, 0.5);
    for (int i = 0; i < 5000; ++i) {
        double const a = i % 10 == 0 ? 0.0 : number(random);
        double const b = a + number(random) * 0.2;
        double const r = margin(random);
        double const d = margin(random) / 4;
        bool const close = std::fabs(a - b) <= r * std::fmax(std::fabs(a), std::fabs(b));
        bool const zero = (a == 0 || b == 0) && std::fabs(a - b) <= r;
        ASSERT_EQ(a <near(r)> b, close || zero);
        ASSERT_EQ(b <near(r)> a, close || zero);
        ASSERT_EQ(a <near(r, d)> b, close || std::fabs(a - b) <= d);
        ASSERT_EQ(b <near(r, d)> a, close || std::fabs(a - b) <= d);
        ASSERT_EQ(a <far(r)> b, !(close || zero));
        ASSERT_EQ(static_cast<float>(a) <near(r)> b, b <near(r)> static_cast<float>(a));
    }
}

TEST(Tolerance, FurtherValuesChainsAndSets)
{
    double const x = 2.0001;
    EXPECT_TRUE(x <near> 1.0 or 2.0);
    EXPECT_FALSE(x <near> 1.0 and 2.0);
    EXPECT_TRUE(1 <lt> x <near> 2 <near> 2.001);
    EXPECT_TRUE(x <near(0.5)> 1.5 and 3);
    EXPECT_TRUE(x <near> one_of(1, 2, 3));
    EXPECT_TRUE(x <far> all_of(1, 3));
    EXPECT_TRUE(x <near> none_of(1, 3));
    static_assert(1 <lt> 2 <near> 2.001);
}

TEST(Tolerance, ComplexNumbers)
{
    using complex = std::complex<double>;
    EXPECT_TRUE(complex(1, 2) <near> complex(1.0001, 2.0001));
    EXPECT_FALSE(complex(1, 2) <near> complex(1, -2));
    EXPECT_TRUE(complex(1, 0) <near> 1);
    EXPECT_TRUE(1.0F <near> complex(1.0001, 0));
    EXPECT_TRUE(complex(0, 0.0005) <near> 0);
    EXPECT_FALSE(complex(0, 0.0005) <near(0.1, 0)> 0);
    EXPECT_FALSE(complex(nan, 0) <near> complex(nan, 0));
    EXPECT_TRUE(complex(infinity, 0) <near> complex(infinity, 0));
    EXPECT_FALSE(complex(infinity, 0) <near> complex(0, infinity));
    EXPECT_TRUE(complex(1.7e308, 1.7e308) <near> complex(1.7001e308, 1.7e308));
    EXPECT_FALSE(complex(1.7e308, 1.7e308) <near> complex(1.7e308, 1.6e308));
    EXPECT_FALSE(complex(1 * smallest, 0) <near(0.3)> complex(2 * smallest, 0));
    EXPECT_TRUE(std::complex<float>(1, 2) <near> complex(1, 2));
}

TEST(Tolerance, RangesElementByElement)
{
    std::vector<double> const a{1.0, 2.0, 0.0};
    std::array<float, 3> const b{1.0005F, 1.999F, 0.0005F};
    EXPECT_TRUE(a <near> b);
    EXPECT_TRUE(b <near> a);
    EXPECT_FALSE(a <near(1e-6)> b);
    EXPECT_FALSE(a <near> std::vector<double>({1.0, 2.0}));
    EXPECT_FALSE(std::vector<double>({1.0, 2.0}) <near> a);
    EXPECT_TRUE(std::vector<double>() <near> std::list<int>());
    EXPECT_FALSE(a <near> std::vector<double>({1.0, 3.0, 0.0}));
    EXPECT_TRUE(a <far> std::vector<double>({1.0, 3.0, 0.0}));
    std::vector<std::vector<int>> const matrix{{1000, 2}, {3}};
    EXPECT_TRUE(matrix <near> std::vector<std::vector<double>>({{1000.5, 2}, {3}}));
    EXPECT_TRUE(std::vector<std::complex<double>>({{1, 1}}) <near> std::vector<std::complex<double>>({{1, 1.0001}}));
    constexpr double fixed[] = {1.0, 2.0};
    static_assert(fixed <near> std::array<int, 2>{1, 2});
}

TEST(Tolerance, ARangeOfItselfHasNoNumbers)
{
    using path = std::filesystem::path;  // the elements of a path are paths
    using opword::angle;
    static_assert(!opword::is_defined_v<angle, decltype(near), path, path>);
    static_assert(!opword::is_defined_v<angle, decltype(near), std::vector<path>, std::vector<path>>);
    static_assert(!opword::is_defined_v<angle, decltype(near), path, std::vector<double>>);
    static_assert(opword::is_defined_v<angle, decltype(near), std::vector<int>, std::vector<double>>);
}

}  // namespace
