// opword/literals.hpp: constant powers as literals.
//
//     1000_pow2          1000 * 1000, an int
//     2_pow40ull         2 to the power of 40, an unsigned long long
//
// The suffixes are _pow0 to _pow63, each also followed by u, l, ul, ll or ull. The number has the type that it would
// have without `_pow...`, and so has the result. Everything is checked by the compiler: a number or a result that does
// not fit is an error.
#ifndef OPWORD_LITERALS_HPP
#define OPWORD_LITERALS_HPP

#include <limits>
#include <type_traits>

namespace opword {

namespace detail {

struct parsed_literal {
    unsigned long long value = 0;
    int base = 10;
    bool is_integer = true;
    bool fits = true;
};

constexpr int digit_value(char c) noexcept
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : 99;
}

template <char... Characters>
constexpr parsed_literal parse_literal() noexcept
{
    constexpr char text[] = {Characters..., '\0'};
    parsed_literal result;
    int i = 0;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        result.base = 16;
        i = 2;
    } else if (text[0] == '0' && (text[1] == 'b' || text[1] == 'B')) {
        result.base = 2;
        i = 2;
    } else if (text[0] == '0') {
        result.base = 8;
    }
    unsigned long long const base = static_cast<unsigned long long>(result.base);
    for (; text[i] != '\0'; ++i) {
        if (text[i] == '\'')
            continue;
        int const digit = digit_value(text[i]);
        if (digit >= result.base) {
            result.is_integer = false;  // 1.5 or 1e3
            return result;
        }
        unsigned long long const next = static_cast<unsigned long long>(digit);
        if (result.value > ((std::numeric_limits<unsigned long long>::max)() - next) / base)
            result.fits = false;
        else
            result.value = result.value * base + next;
    }
    return result;
}

template <class T>
constexpr bool fits_into(unsigned long long value) noexcept
{
    return value <= static_cast<unsigned long long>((std::numeric_limits<T>::max)());
}

struct no_type;

template <class T>
struct literal_type {
    using type = T;
};

// The first of the types that can hold the value. A decimal literal without u never becomes unsigned.
template <unsigned long long Value, bool IsDecimal, class First, class... More>
constexpr auto find_literal_type() noexcept
{
    if constexpr (fits_into<First>(Value) && !(IsDecimal && std::is_unsigned_v<First>))
        return literal_type<First>{};
    else if constexpr (sizeof...(More) > 0)
        return find_literal_type<Value, IsDecimal, More...>();
    else
        return literal_type<no_type>{};
}

struct suffix_none {
    template <unsigned long long Value, bool IsDecimal>
    using type = typename decltype(find_literal_type<Value, IsDecimal, int, unsigned, long, unsigned long, long long,
                                                     unsigned long long>())::type;
};
struct suffix_u {
    template <unsigned long long Value, bool>
    using type =
        typename decltype(find_literal_type<Value, false, unsigned, unsigned long, unsigned long long>())::type;
};
struct suffix_l {
    template <unsigned long long Value, bool IsDecimal>
    using type = typename decltype(find_literal_type<Value, IsDecimal, long, unsigned long, long long,
                                                     unsigned long long>())::type;
};
struct suffix_ul {
    template <unsigned long long Value, bool>
    using type = typename decltype(find_literal_type<Value, false, unsigned long, unsigned long long>())::type;
};
struct suffix_ll {
    template <unsigned long long Value, bool IsDecimal>
    using type = typename decltype(find_literal_type<Value, IsDecimal, long long, unsigned long long>())::type;
};
struct suffix_ull {
    template <unsigned long long Value, bool>
    using type = typename decltype(find_literal_type<Value, false, unsigned long long>())::type;
};

struct literal_result {
    unsigned long long value = 1;
    bool fits = true;
};

constexpr literal_result literal_power(unsigned long long base, int exponent, unsigned long long largest) noexcept
{
    literal_result result;
    for (int i = 0; i < exponent; ++i) {
        if (base != 0 && result.value > largest / base) {
            result.fits = false;
            return result;
        }
        result.value *= base;
    }
    return result;
}

template <int Exponent, class Suffix, char... Characters>
constexpr auto power_literal() noexcept
{
    constexpr parsed_literal number = parse_literal<Characters...>();
    static_assert(number.is_integer, "opword: a power literal begins with an integer");
    static_assert(number.fits, "opword: the number in the power literal is too large for every integer type");
    if constexpr (number.is_integer && number.fits) {
        using type = typename Suffix::template type<number.value, number.base == 10>;
        static_assert(!std::is_same_v<type, no_type>,
                      "opword: the number in the power literal is too large for every type of this suffix");
        if constexpr (!std::is_same_v<type, no_type>) {
            constexpr literal_result result = literal_power(
                number.value, Exponent, static_cast<unsigned long long>((std::numeric_limits<type>::max)()));
            static_assert(result.fits, "opword: the power does not fit into the type of the literal");
            return static_cast<type>(result.value);
        }
    }
}

}  // namespace detail

inline namespace literals {

#define OPWORD_DETAIL_POWER_LITERAL(n, letters, kind)                                                                  \
    template <char... Characters>                                                                                      \
    constexpr auto operator""_pow##n##letters() noexcept                                                               \
    {                                                                                                                  \
        return detail::power_literal<n, detail::kind, Characters...>();                                                \
    }
#define OPWORD_DETAIL_POWER_LITERALS(n)                                                                                \
    OPWORD_DETAIL_POWER_LITERAL(n, , suffix_none)                                                                      \
    OPWORD_DETAIL_POWER_LITERAL(n, u, suffix_u)                                                                        \
    OPWORD_DETAIL_POWER_LITERAL(n, l, suffix_l)                                                                        \
    OPWORD_DETAIL_POWER_LITERAL(n, ul, suffix_ul)                                                                      \
    OPWORD_DETAIL_POWER_LITERAL(n, ll, suffix_ll)                                                                      \
    OPWORD_DETAIL_POWER_LITERAL(n, ull, suffix_ull)
#define OPWORD_DETAIL_TEN_POWER_LITERALS(tens)                                                                         \
    OPWORD_DETAIL_POWER_LITERALS(tens##0)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##1)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##2)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##3)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##4)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##5)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##6)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##7)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##8)                                                                              \
    OPWORD_DETAIL_POWER_LITERALS(tens##9)

OPWORD_DETAIL_TEN_POWER_LITERALS()
OPWORD_DETAIL_TEN_POWER_LITERALS(1)
OPWORD_DETAIL_TEN_POWER_LITERALS(2)
OPWORD_DETAIL_TEN_POWER_LITERALS(3)
OPWORD_DETAIL_TEN_POWER_LITERALS(4)
OPWORD_DETAIL_TEN_POWER_LITERALS(5)
OPWORD_DETAIL_POWER_LITERALS(60)
OPWORD_DETAIL_POWER_LITERALS(61)
OPWORD_DETAIL_POWER_LITERALS(62)
OPWORD_DETAIL_POWER_LITERALS(63)

#undef OPWORD_DETAIL_TEN_POWER_LITERALS
#undef OPWORD_DETAIL_POWER_LITERALS
#undef OPWORD_DETAIL_POWER_LITERAL

}  // namespace literals

}  // namespace opword

#endif
