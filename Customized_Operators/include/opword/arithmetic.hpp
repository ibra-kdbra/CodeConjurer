// opword/arithmetic.hpp: power, modulus and real division.
//
//     a /xx/ b      a to the power of b
//     a /mod/ b     the remainder r of a / b with 0 <= r < b
//     a /over/ b    a / b as double, also for integers; over_float and over_long_double for the other types
#ifndef OPWORD_ARITHMETIC_HPP
#define OPWORD_ARITHMETIC_HPP

#include <limits>
#include <stdexcept>
#include <type_traits>

#include <opword/core.hpp>
#include <opword/detail/floating.hpp>
#include <opword/detail/values.hpp>

namespace opword {

namespace names {
struct xx;
struct mod;
struct over;
struct over_float;
struct over_long_double;
}  // namespace names

namespace detail {

template <class T>
constexpr T checked_product(T a, T b)
{
    T product = 0;
#if defined(__GNUC__) || defined(__clang__)
    bool const fits = !__builtin_mul_overflow(a, b, &product);
#else
    constexpr T largest = (std::numeric_limits<T>::max)();
    constexpr T smallest = (std::numeric_limits<T>::min)();
    bool const fits = a == 0 || b == 0 ||
                      (a > 0 ? (b > 0 ? a <= largest / b : b >= smallest / a)
                             : (b > 0 ? a >= smallest / b : a >= largest / b));
    if (fits)
        product = static_cast<T>(a * b);
#endif
    if (!fits)
        throw std::overflow_error("opword: the power does not fit into the type of the base");
    return product;
}

template <class T, class Exponent>
constexpr T integer_power(T base, Exponent exponent)
{
    if constexpr (is_signed_integer<Exponent>) {
        if (exponent < 0) {
            if (base == 1)
                return 1;
            if constexpr (is_signed_integer<T>) {
                if (base == -1)
                    return exponent % 2 == 0 ? 1 : -1;
            }
            if (base == 0)
                throw std::domain_error("opword: 0 to a negative power does not exist");
            throw std::domain_error(
                "opword: an integer to a negative power is no integer; use a floating point base, such as 2.0 /xx/ -1");
        }
    }
    // Squares are calculated only as long as they are needed: if one of them does not fit, the result does not either.
    T result = 1;
    for (;;) {
        if (exponent % 2 != 0)
            result = checked_product(result, base);
        exponent /= 2;
        if (exponent == 0)
            return result;
        base = checked_product(base, base);
    }
}

struct power {
    template <class A, class B, std::enable_if_t<is_number<A> && is_number<B>, int> = 0>
    constexpr auto operator()(A a, B b) const noexcept(std::is_floating_point_v<A> || std::is_floating_point_v<B>)
    {
        if constexpr (std::is_floating_point_v<A> || std::is_floating_point_v<B>)
            return floating_power(a, b);
        else
            return integer_power(promoted(a), promoted(b));
    }
};

struct modulus {
    template <class A, class B, std::enable_if_t<is_number<A> && is_number<B>, int> = 0>
    constexpr auto operator()(A a, B b) const
    {
        if constexpr (std::is_floating_point_v<A> || std::is_floating_point_v<B>) {
            using result = decltype(std::fmod(a, b));
            return floating(static_cast<result>(a), static_cast<result>(b));
        } else {
            return integers(promoted(a), promoted(b));
        }
    }

private:
    static constexpr char const* message = "opword: the modulus must be greater than 0";

    template <class A, class B>
    static constexpr B integers(A a, B b)
    {
        if (b <= 0)
            throw std::domain_error(message);
        using wide = typename unsigned_of<std::conditional_t<(sizeof(A) > sizeof(B)), A, B>>::type;
        wide const divisor = static_cast<wide>(b);
        if constexpr (is_signed_integer<A>) {
            if (a < 0) {
                // The magnitude is calculated without a sign, because the smallest number has no positive counterpart.
                wide const magnitude = wide(0) - static_cast<wide>(a);
                wide const rest = magnitude % divisor;
                return static_cast<B>(rest == 0 ? wide(0) : divisor - rest);
            }
        }
        return static_cast<B>(static_cast<wide>(a) % divisor);
    }

    template <class T>
    static constexpr T floating(T a, T b)
    {
        if (b <= 0)
            throw std::domain_error(message);
        T const rest = remainder_of(a, b);
        if (rest < 0) {
            T const result = is_finite(b) ? rest + b : b;
            return result < b ? result : T(0);  // a tiny negative number is rounded up to b
        }
        return rest + T(0);  // no negative zero
    }
};

template <class T>
struct quotient {
    template <class A, class B, std::enable_if_t<is_number<A> && is_number<B>, int> = 0>
    constexpr T operator()(A a, B b) const noexcept
    {
        T const dividend = static_cast<T>(a);
        T const divisor = static_cast<T>(b);
        if (OPWORD_DETAIL_CONSTANT_EVALUATED() && divisor == 0) {
            // No compiler divides by zero in a constant expression, so the result is given here.
            if (is_nan(dividend) || dividend == 0)
                return limits<T>::quiet_NaN();
            return is_negative(dividend) == is_negative(divisor) ? limits<T>::infinity() : -limits<T>::infinity();
        }
        return dividend / divisor;
    }
};

}  // namespace detail

inline namespace words {

// a /xx/ b. Two integers give an integer of the type of a * a; std::overflow_error if the result does not fit into it,
// std::domain_error for a negative exponent, unless the base is 1 or -1. With a floating point number on one side it is
// std::pow. The power of 0 is 1 for every base.
inline constexpr auto xx = define<names::xx, slash>(detail::power{});

// a /mod/ b. The result r satisfies 0 <= r < b, and a - r is a multiple of b. std::domain_error if b is not positive.
// Integers of all types give the exact result in the type of b, floating point numbers that of std::fmod for a >= 0.
inline constexpr auto mod = define<names::mod, slash>(detail::modulus{});

// a /over/ b. Both numbers are converted to double (float, long double) first, so 1 /over/ 4 is 0.25. A division by
// zero gives an infinity or not-a-number.
inline constexpr auto over = define<names::over, slash>(detail::quotient<double>{});
inline constexpr auto over_float = define<names::over_float, slash>(detail::quotient<float>{});
inline constexpr auto over_long_double = define<names::over_long_double, slash>(detail::quotient<long double>{});

}  // namespace words

}  // namespace opword

#endif
