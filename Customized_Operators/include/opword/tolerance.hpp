// opword/tolerance.hpp: comparison with a tolerance.
//
//     a <near> b           a and b differ by at most 0.1 % of the larger magnitude, or one of them is 0 and the other
//                          one at most 0.001 away
//     a <near(r)> b        the same with the margin r instead of 0.001
//     a <near(r, d)> b     |a - b| <= max(r * max(|a|, |b|), d), the rule of math.isclose in Python
//     a <far> b            the opposite, also with margins
//
// Synonyms: `~is` for near, `!~is` and `~is_not` for far. `approx` and `not_approx` are there because some system
// headers define `near` and `far` as macros.
#ifndef OPWORD_TOLERANCE_HPP
#define OPWORD_TOLERANCE_HPP

#include <complex>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <opword/comparison.hpp>
#include <opword/core.hpp>
#include <opword/detail/floating.hpp>
#include <opword/detail/range.hpp>
#include <opword/detail/values.hpp>

#if defined(_MSC_VER) || defined(__GNUC__) || defined(__clang__)
#pragma push_macro("near")
#pragma push_macro("far")
#endif
#undef near
#undef far

namespace opword {

namespace names {
struct near;
struct far;
}  // namespace names

// The margins that the word carries. `absolute` counts for every pair of numbers, `at_zero` only if one of them is 0.
template <class T>
struct margins {
    T relative;
    T absolute;
    T at_zero;
};

namespace detail {

OPWORD_DETAIL_OPPOSITES(near, far);

template <class T>
struct is_complex : std::false_type {};
template <class T>
struct is_complex<std::complex<T>> : std::true_type {
    using value_type = T;
};

template <class T>
struct number_of {  // the type of the real numbers in T
    using type = T;
};
template <class T>
struct number_of<std::complex<T>> {
    using type = T;
};

// The type for the calculation: the widest one of the operands and the margins, but at least double.
template <class... T>
using wider = std::conditional_t<(std::is_same_v<std::remove_cv_t<typename number_of<std::remove_cv_t<T>>::type>,
                                                 long double> ||
                                  ...),
                                 long double, double>;

template <class T, class Number>
constexpr twofold<T> to_twofold(Number number) noexcept
{
    if constexpr (is_integer<Number>) {
        auto const value = promoted(number);
        using magnitude_type = typename unsigned_of<std::remove_const_t<decltype(value)>>::type;
        bool const negative = value < 0;
        magnitude_type rest = negative ? magnitude_type(0) - static_cast<magnitude_type>(value)
                                       : static_cast<magnitude_type>(value);
        twofold<T> sum{0, 0};
        T unit = 1;
        while (rest != 0) {  // 32 bits are exact in every type used here
            sum = twofold<T>{static_cast<T>(static_cast<unsigned long>(rest % 4294967296U)) * unit, 0} + sum;
            rest = static_cast<magnitude_type>(rest / 65536U / 65536U);
            unit *= 4294967296.0F;
        }
        return negative ? -sum : sum;
    } else {
        return {static_cast<T>(number), 0};
    }
}

// Are two finite numbers near? They are given with all their digits.
template <class T>
constexpr bool near_with_all_digits(twofold<T> const& a, twofold<T> const& b, margins<T> const& margin) noexcept
{
    auto const magnitude = [](twofold<T> const& x) { return x.high < 0 ? -x : x; };
    auto const distance = magnitude(a + -b);
    auto const size_a = magnitude(a);
    auto const size_b = magnitude(b);
    auto const larger = size_a <= size_b ? size_b : size_a;
    bool const one_is_zero = a.high == 0 || b.high == 0;
    return margin.relative >= 2 || distance <= larger * twofold<T>{margin.relative, 0} ||
           distance <= twofold<T>{margin.absolute, 0} || (one_is_zero && distance <= twofold<T>{margin.at_zero, 0});
}

template <class T>
constexpr bool near_as_floating(T a, T b, margins<T> const& margin) noexcept
{
    if (is_nan(a) || is_nan(b))
        return false;
    if (a == b)
        return true;
    if (!is_finite(a) || !is_finite(b))
        return false;
    // The distance is never larger than twice the larger magnitude. After this question nothing can overflow.
    if (margin.relative >= 2)
        return true;
    T const size_a = absolute(a);
    T const size_b = absolute(b);
    T const larger = size_a < size_b ? size_b : size_a;
    if (larger <= margin.absolute / 2 && larger >= (limits<T>::min)())
        return true;
    if ((a == 0 || b == 0) && larger <= margin.at_zero)
        return true;

    // Very large numbers are divided by 4, very small ones multiplied by a power of 2. Neither changes a digit.
    constexpr T up = static_cast<T>(1ULL << 62) * static_cast<T>(1ULL << 62);
    constexpr T low_end = (limits<T>::min)() * up;
    T factor = 1;
    if (larger > (limits<T>::max)() / 4)
        factor = T(0.25);
    else if (larger < low_end) {
        if (margin.absolute >= 1)
            return true;
        factor = up;
    }
    T const distance = absolute(a * factor - b * factor);
    return distance <= margin.relative * (larger * factor) || distance <= margin.absolute * factor;
}

template <class A, class B, class T>
constexpr bool near_numbers(A a, B b, margins<T> const& margin) noexcept
{
    if constexpr (is_integer<A> || is_integer<B>) {
        // As long as the numbers and their distance fit into T, T is good enough. Otherwise all digits are used.
        constexpr T large = static_cast<T>(1ULL << 62) * static_cast<T>(1ULL << 62) * static_cast<T>(1ULL << 62);
        auto const all_a = to_twofold<T>(a);
        auto const all_b = to_twofold<T>(b);
        if (absolute(all_a.high) < large && absolute(all_b.high) < large &&
            (all_a.low != 0 || all_b.low != 0 || exact_sum(all_a.high, -all_b.high).low != 0))
            return near_with_all_digits(all_a, all_b, margin);
        return near_as_floating(all_a.high, all_b.high, margin);
    } else {
        return near_as_floating(static_cast<T>(a), static_cast<T>(b), margin);
    }
}

template <class T, class Number>
std::complex<T> to_complex(Number const& number) noexcept
{
    if constexpr (is_complex<Number>::value)
        return std::complex<T>(static_cast<T>(number.real()), static_cast<T>(number.imag()));
    else
        return std::complex<T>(static_cast<T>(number), T(0));
}

template <class T>
bool near_complex(std::complex<T> a, std::complex<T> b, margins<T> const& margin) noexcept
{
    T const parts[] = {absolute(a.real()), absolute(a.imag()), absolute(b.real()), absolute(b.imag())};
    T largest = 0;
    for (T const part : parts) {
        if (is_nan(part))
            return false;
        largest = part > largest ? part : largest;
    }
    if (a == b)
        return true;
    if (!is_finite(largest))
        return false;
    if (margin.relative >= 2)
        return true;
    T factor = 1;
    T const up = static_cast<T>(1ULL << 62) * static_cast<T>(1ULL << 62);
    if (largest > (limits<T>::max)() / 16)
        factor = T(0.0625);
    else if (largest < (limits<T>::min)() * up) {
        if (margin.absolute >= 1 || ((a == T(0) || b == T(0)) && margin.at_zero >= 1))
            return true;
        factor = up;
    }
    a *= factor;
    b *= factor;
    T const size_a = std::abs(a);
    T const size_b = std::abs(b);
    T const distance = std::abs(a - b);
    return distance <= margin.relative * (size_a < size_b ? size_b : size_a) || distance <= margin.absolute * factor ||
           ((a == T(0) || b == T(0)) && distance <= margin.at_zero * factor);
}

template <class A, class B>
constexpr bool can_be_near() noexcept
{
    using a = std::remove_cv_t<A>;
    using b = std::remove_cv_t<B>;
    if constexpr (is_text<a> || is_text<b>)
        return false;
    else if constexpr ((is_number<a> || is_complex<a>::value) && (is_number<b> || is_complex<b>::value))
        return true;
    else if constexpr (is_range<A>::value && is_range<B>::value) {
        if constexpr (std::is_same_v<std::remove_cv_t<element_of<A>>, a> ||
                      std::is_same_v<std::remove_cv_t<element_of<B>>, b>)
            return false;  // a path consists of paths and never of numbers
        else
            return can_be_near<element_of<A>, element_of<B>>();
    } else
        return false;
}

template <class T>
struct near_relation {
    margins<T> margin;

    template <class Left, class Right>
    static constexpr bool defined() noexcept
    {
        return can_be_near<Left, Right>();
    }
    template <class Left, class Right>
    static constexpr bool has_noexcept() noexcept
    {
        return !is_range<Left>::value;
    }

    template <class Left, class Right>
    constexpr bool holds(Left& left, Right& right) const noexcept(has_noexcept<Left, Right>())
    {
        using a = std::remove_cv_t<Left>;
        using b = std::remove_cv_t<Right>;
        if constexpr (is_range<Left>::value) {
            auto i = range_access::first(left);
            auto j = range_access::first(right);
            auto const end_i = range_access::last(left);
            auto const end_j = range_access::last(right);
            for (; i != end_i && j != end_j; ++i, ++j) {
                auto&& one = *i;
                auto&& other = *j;
                if (!holds(one, other))
                    return false;
            }
            return !(i != end_i) && !(j != end_j);
        } else {
            using number = wider<a, b, T>;
            margins<number> const wide{static_cast<number>(margin.relative), static_cast<number>(margin.absolute),
                                       static_cast<number>(margin.at_zero)};
            if constexpr (is_complex<a>::value || is_complex<b>::value)
                return near_complex(to_complex<number>(left), to_complex<number>(right), wide);
            else
                return near_numbers<a, b>(left, right, wide);
        }
    }

    template <class Relative>
    static constexpr auto with(Relative relative)
    {
        using number = wider<Relative, double>;
        number const r = checked<number>(relative);
        return near_relation<number>{{r, 0, r}};
    }
    template <class Relative, class Absolute>
    static constexpr auto with(Relative relative, Absolute absolute_margin)
    {
        using number = wider<Relative, Absolute, double>;
        return near_relation<number>{{checked<number>(relative), checked<number>(absolute_margin), 0}};
    }

    constexpr margins<T> carried() const noexcept { return margin; }

private:
    template <class Number, class Margin>
    static constexpr Number checked(Margin margin)
    {
        static_assert(is_number<Margin>, "opword: the margins of near and far are numbers");
        Number const value = static_cast<Number>(margin);
        if (!(value >= 0) || !is_finite(value))
            throw std::invalid_argument("opword: a margin of near and far must be finite and not negative");
        return value;
    }
};

}  // namespace detail

// `~is` is near, `~is_not` is far.
template <bool Negated>
constexpr auto operator~(word<std::conditional_t<Negated, names::is_not, names::is>,
                              detail::predicate<detail::plain_relation<detail::relation_equal>, Negated>> const&)
{
    using definition = detail::predicate<detail::near_relation<double>, Negated>;
    return word<std::conditional_t<Negated, names::far, names::near>, definition>(
        definition{{{0.001, 0.0, 0.001}}});
}

inline namespace words {

inline constexpr auto near =
    detail::comparison_word<names::near>(detail::near_relation<double>{{0.001, 0.0, 0.001}});
inline constexpr auto far = !near;
inline constexpr auto approx = near;
inline constexpr auto not_approx = far;

}  // namespace words

}  // namespace opword

#if defined(_MSC_VER) || defined(__GNUC__) || defined(__clang__)
#pragma pop_macro("near")
#pragma pop_macro("far")
#endif

#endif
