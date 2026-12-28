// opword/detail/floating.hpp: the few functions of <cmath> that the words need, usable in constant expressions.
//
// At run time the standard functions are called. While compiling, the remainder is exact, and the power is calculated
// with twice the digits of the type and rounded at the end.
#ifndef OPWORD_DETAIL_FLOATING_HPP
#define OPWORD_DETAIL_FLOATING_HPP

#include <cmath>
#include <limits>
#include <type_traits>

#if defined(__has_builtin)
#if __has_builtin(__builtin_is_constant_evaluated)
#define OPWORD_DETAIL_CONSTANT_EVALUATED() __builtin_is_constant_evaluated()
#endif
#endif
#if !defined(OPWORD_DETAIL_CONSTANT_EVALUATED) && defined(_MSC_VER) && _MSC_VER >= 1925
#define OPWORD_DETAIL_CONSTANT_EVALUATED() __builtin_is_constant_evaluated()
#endif
#if !defined(OPWORD_DETAIL_CONSTANT_EVALUATED)
// Without the question the slower functions are used everywhere. The results are the same.
#define OPWORD_DETAIL_CONSTANT_EVALUATED() true
#endif

namespace opword::detail {

template <class T>
using limits = std::numeric_limits<T>;

template <class T>
constexpr T absolute(T value) noexcept
{
    return value < 0 ? -value : value + T(0);  // -0.0 becomes 0.0
}

template <class T>
constexpr bool is_nan(T value) noexcept
{
    return value != value;
}

template <class T>
constexpr bool is_finite(T value) noexcept
{
    return value >= limits<T>::lowest() && value <= (limits<T>::max)();
}

// value * 2^exponent for a positive value. It is rounded once, also if the result lies below the normal range.
template <class T>
constexpr T scaled(T value, long exponent) noexcept
{
    constexpr T step = static_cast<T>(1ULL << 62);
    while (exponent > 0) {
        long const part = exponent < 62 ? exponent : 62;
        T const factor = static_cast<T>(1ULL << part);
        if (value > (limits<T>::max)() / factor)
            return limits<T>::infinity();
        value *= factor;
        exponent -= part;
    }
    for (; exponent <= -62 && value >= (limits<T>::min)() * step; exponent += 62)
        value /= step;
    if (exponent < -(62 + limits<T>::digits + 2))
        return 0;
    T divisor = 1;
    for (; exponent < 0; ++exponent)
        divisor *= 2;
    return value / divisor;
}

// The exact remainder of a / b for a >= 0 and b > 0, both finite: subtract b * 2^n for falling n. No step rounds.
template <class T>
constexpr T exact_remainder(T a, T b) noexcept
{
    T part = b;
    while (part <= a / 2)
        part *= 2;
    for (;;) {
        if (a >= part)
            a -= part;
        if (part <= b)
            return a;
        part /= 2;
    }
}

template <class T>
constexpr T remainder_of(T a, T b) noexcept
{
    if (!OPWORD_DETAIL_CONSTANT_EVALUATED())
        return std::fmod(a, b);
    if (is_nan(a) || is_nan(b) || !is_finite(a) || b == 0)
        return limits<T>::quiet_NaN();
    if (!is_finite(b))
        return a;
    T const rest = exact_remainder(absolute(a), absolute(b));
    return a < 0 ? -rest : rest;
}

// ---------------------------------------------------------------------------------------------------------------------
// Numbers with twice the digits: the exact sum of `high` and `low`, where `low` is below the last digit of `high`

template <class T>
struct twofold {
    T high;
    T low;
};

template <class T>
constexpr twofold<T> exact_sum(T a, T b) noexcept
{
    T const sum = a + b;
    T const part = sum - a;
    return {sum, (a - (sum - part)) + (b - part)};
}

template <class T>
constexpr twofold<T> exact_product(T a, T b) noexcept
{
    T const product = a * b;
#if defined(__GNUC__) || defined(__clang__)
    if (!OPWORD_DETAIL_CONSTANT_EVALUATED()) {  // compilers may contract the operations below at run time
        if constexpr (std::is_same_v<T, long double>)
            return {product, __builtin_fmal(a, b, -product)};
        else if constexpr (std::is_same_v<T, double>)
            return {product, __builtin_fma(a, b, -product)};
        else
            return {product, __builtin_fmaf(a, b, -product)};
    }
#endif
    // Both factors are split into halves of which the products are exact.
    constexpr T splitter = static_cast<T>((1ULL << ((limits<T>::digits + 1) / 2)) + 1);
    T const cut_a = splitter * a;
    T const cut_b = splitter * b;
    T const high_a = cut_a - (cut_a - a);
    T const high_b = cut_b - (cut_b - b);
    T const low_a = a - high_a;
    T const low_b = b - high_b;
    return {product, ((high_a * high_b - product) + high_a * low_b + low_a * high_b) + low_a * low_b};
}

template <class T>
constexpr twofold<T> normalized(T high, T low) noexcept
{
    T const sum = high + low;
    return {sum, low - (sum - high)};
}

template <class T>
constexpr twofold<T> operator+(twofold<T> const& a, twofold<T> const& b) noexcept
{
    auto const high = exact_sum(a.high, b.high);
    auto const low = exact_sum(a.low, b.low);
    auto const sum = normalized(high.high, high.low + low.high);
    return normalized(sum.high, sum.low + low.low);
}

template <class T>
constexpr twofold<T> operator-(twofold<T> const& a) noexcept
{
    return {-a.high, -a.low};
}

template <class T>
constexpr twofold<T> operator*(twofold<T> const& a, twofold<T> const& b) noexcept
{
    auto const product = exact_product(a.high, b.high);
    return normalized(product.high, product.low + (a.high * b.low + a.low * b.high));
}

template <class T>
constexpr twofold<T> operator/(twofold<T> const& a, twofold<T> const& b) noexcept
{
    // Long division: every step adds the digits that the quotient still lacks.
    T const first = a.high / b.high;
    auto rest = a + -(b * twofold<T>{first, 0});
    T const second = rest.high / b.high;
    rest = rest + -(b * twofold<T>{second, 0});
    T const third = rest.high / b.high;
    return normalized(first, second) + twofold<T>{third, 0};
}

template <class T>
constexpr bool operator<=(twofold<T> const& a, twofold<T> const& b) noexcept
{
    return a.high < b.high || (a.high == b.high && a.low <= b.low);
}

// ---------------------------------------------------------------------------------------------------------------------
// Power

// 2 * (s + s^3/3 + s^5/5 + ...) with s = (x - 1) / (x + 1) is the natural logarithm of x.
template <class T>
constexpr twofold<T> logarithm(T x) noexcept  // quick for x near 1
{
    auto const s = exact_sum(x, T(-1)) / exact_sum(x, T(1));
    auto const square = s * s;
    auto sum = s;
    auto power = s;
    for (int n = 3; absolute(power.high) > absolute(s.high) * limits<T>::epsilon() * limits<T>::epsilon() / 64; n += 2) {
        power = power * square;
        sum = sum + power / twofold<T>{static_cast<T>(n), 0};
    }
    return {sum.high * 2, sum.low * 2};
}

template <class T>
constexpr twofold<T> exponential(twofold<T> const& x) noexcept  // for |x| < 1
{
    twofold<T> sum{1, 0};
    twofold<T> term{1, 0};
    for (int n = 1; absolute(term.high) > limits<T>::epsilon() * limits<T>::epsilon() / 64; ++n) {
        term = term * x / twofold<T>{static_cast<T>(n), 0};
        sum = sum + term;
    }
    return sum;
}

template <class T>
inline constexpr twofold<T> ln2 = logarithm(T(2));

template <class T>
constexpr T power_of_positive(T x, T y) noexcept  // both finite, x > 0
{
    // x = fraction * 2^exponent with a fraction near 1
    long exponent = 0;
    constexpr T big = static_cast<T>(1ULL << 62);
    for (; x >= big; exponent += 62)
        x /= big;
    for (; x <= 1 / big; exponent -= 62)
        x *= big;
    for (; x > T(1.5); ++exponent)
        x /= 2;
    for (; x < T(0.75); --exponent)
        x *= 2;

    auto const log_x = logarithm(x) + ln2<T> * twofold<T>{static_cast<T>(exponent), 0};
    // The logarithm of the number next to 1 is about epsilon / 2, so a larger exponent leads out of the range at once.
    if (absolute(y) >= 65536 / limits<T>::epsilon())
        return log_x.high == 0 ? T(1) : (log_x.high > 0) == (y > 0) ? limits<T>::infinity() : T(0);

    auto const log_result = log_x * twofold<T>{y, 0};
    T const twos = log_result.high / ln2<T>.high;
    if (twos > limits<T>::max_exponent + 1)
        return limits<T>::infinity();
    if (twos < limits<T>::min_exponent - limits<T>::digits - 2)
        return 0;
    long const whole = static_cast<long>(twos < 0 ? twos - T(0.5) : twos + T(0.5));
    auto const rest = log_result + -(ln2<T> * twofold<T>{static_cast<T>(whole), 0});
    return scaled(exponential(rest).high, whole);
}

template <class T>
constexpr bool is_negative(T value) noexcept
{
#if defined(__GNUC__) || defined(__clang__)
    if constexpr (std::is_same_v<T, long double>)
        return __builtin_copysignl(1.0L, value) < 0;
    else
        return __builtin_copysign(1.0, static_cast<double>(value)) < 0;
#else
    return value < 0;
#endif
}

// The rules of std::pow for the special values, then the calculation.
template <class T>
constexpr T constant_power(T x, T y) noexcept
{
    constexpr T infinity = limits<T>::infinity();
    if (y == 0 || x == 1)
        return 1;
    if (is_nan(x) || is_nan(y))
        return limits<T>::quiet_NaN();
    T const size = absolute(x);
    if (!is_finite(y))
        return size == 1 ? T(1) : (size > 1) == (y > 0) ? infinity : T(0);
    bool const is_whole = exact_remainder(absolute(y), T(1)) == 0;
    bool const flips_sign = is_whole && is_negative(x) && exact_remainder(absolute(y), T(2)) == 1;
    if (x < 0 && is_finite(x) && !is_whole)
        return limits<T>::quiet_NaN();
    T const result = size == 0 || !is_finite(x) ? ((size == 0) == (y > 0) ? T(0) : infinity)
                                                : power_of_positive(size, y);
    return flips_sign ? -result : result;
}

template <class A, class B>
constexpr auto floating_power(A a, B b) noexcept
{
    using result = decltype(std::pow(a, b));
    if (!OPWORD_DETAIL_CONSTANT_EVALUATED())
        return static_cast<result>(std::pow(a, b));
    if constexpr (std::is_same_v<result, float>) {
        double const wide = constant_power<double>(a, b);
        constexpr double largest = (limits<float>::max)();
        double const size = absolute(wide);
        if (size > largest && is_finite(size)) {  // half a unit above the largest float is still rounded down
            float const rounded =
                size < largest + largest * limits<float>::epsilon() / 4 ? (limits<float>::max)() : limits<float>::infinity();
            return wide < 0 ? -rounded : rounded;
        }
        return static_cast<float>(wide);
    } else {
        return constant_power<result>(static_cast<result>(a), static_cast<result>(b));
    }
}

}  // namespace opword::detail

#endif
