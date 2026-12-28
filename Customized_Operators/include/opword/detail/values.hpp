// opword/detail/values.hpp: comparing two values the way a reader expects it: integers by value, texts by content.
#ifndef OPWORD_DETAIL_VALUES_HPP
#define OPWORD_DETAIL_VALUES_HPP

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

#include <opword/core.hpp>

namespace opword::detail {

// ---------------------------------------------------------------------------------------------------------------------
// Integers

#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 signed_128;
__extension__ typedef unsigned __int128 unsigned_128;
template <class T>
inline constexpr bool is_128 = std::is_same_v<T, signed_128> || std::is_same_v<T, unsigned_128>;
#else
template <class T>
inline constexpr bool is_128 = false;
#endif

template <class T>
inline constexpr bool is_integer = std::is_integral_v<T> || is_128<std::remove_cv_t<T>>;

template <class T>
inline constexpr bool is_number = is_integer<T> || std::is_floating_point_v<T>;

template <class T>
inline constexpr bool is_plain_enum = std::is_enum_v<T> && std::is_convertible_v<T, int>;

template <class T>
constexpr auto promoted(T value) noexcept
{
    if constexpr (std::is_enum_v<T>)
        return +static_cast<std::underlying_type_t<T>>(value);
    else
        return +value;
}

template <class T>
inline constexpr bool is_signed_integer = static_cast<T>(-1) < static_cast<T>(0);

template <class T>
struct unsigned_of : std::make_unsigned<T> {};
#if defined(__SIZEOF_INT128__)
template <>
struct unsigned_of<signed_128> {
    using type = unsigned_128;
};
template <>
struct unsigned_of<unsigned_128> {
    using type = unsigned_128;
};
#endif

// -1, 0 or 1, for two promoted integers of any types.
template <class A, class B>
constexpr int order_of_integers(A a, B b) noexcept
{
    if constexpr (is_signed_integer<A> == is_signed_integer<B>) {
        return a < b ? -1 : b < a ? 1 : 0;
    } else if constexpr (is_signed_integer<A>) {
        if (a < 0)
            return -1;
        auto const magnitude = static_cast<typename unsigned_of<A>::type>(a);
        return magnitude < b ? -1 : b < magnitude ? 1 : 0;
    } else {
        return -order_of_integers(b, a);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Texts: strings, string views, literals, arrays of characters and pointers to characters

template <class T>
inline constexpr bool is_character = std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
#if defined(__cpp_char8_t)
                                     std::is_same_v<T, char8_t> ||
#endif
                                     std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t>;

struct any_traits {};  // a plain pointer or array follows the character traits of the other text

template <class Character, class Traits>
struct text_kind {
    static constexpr bool is_text = true;
    using character = Character;
    using traits = Traits;
};

struct no_text {
    static constexpr bool is_text = false;
};

template <class T>
struct text_of : no_text {};
template <class T>
struct text_of<T*>
    : std::conditional_t<is_character<std::remove_const_t<T>>, text_kind<std::remove_const_t<T>, any_traits>, no_text> {
};
template <class T, std::size_t Size>
struct text_of<T[Size]>
    : std::conditional_t<is_character<std::remove_const_t<T>>, text_kind<std::remove_const_t<T>, any_traits>, no_text> {
};
template <class T, std::size_t Size>
struct text_of<T const[Size]> : text_of<T[Size]> {};
template <class Character, class Traits, class Allocator>
struct text_of<std::basic_string<Character, Traits, Allocator>> : text_kind<Character, Traits> {};
template <class Character, class Traits>
struct text_of<std::basic_string_view<Character, Traits>> : text_kind<Character, Traits> {};

template <class T>
inline constexpr bool is_text = text_of<bare<T>>::is_text;

template <class T>
inline constexpr bool is_plain_text = is_text<T> && (std::is_array_v<bare<T>> || std::is_pointer_v<bare<T>>);

template <class A, class B>
constexpr auto find_common_text() noexcept
{
    if constexpr (is_text<A> && is_text<B>) {
        using a = text_of<bare<A>>;
        using b = text_of<bare<B>>;
        if constexpr (!std::is_same_v<typename a::character, typename b::character>)
            return no_text{};
        else if constexpr (std::is_same_v<typename a::traits, any_traits> &&
                           std::is_same_v<typename b::traits, any_traits>)
            return text_kind<typename a::character, std::char_traits<typename a::character>>{};
        else if constexpr (std::is_same_v<typename a::traits, any_traits>)
            return b{};
        else if constexpr (std::is_same_v<typename b::traits, any_traits> ||
                           std::is_same_v<typename a::traits, typename b::traits>)
            return a{};
        else
            return no_text{};
    } else {
        return no_text{};
    }
}

template <class A, class B>
struct common_text : decltype(find_common_text<A, B>()) {};

template <class View>
struct text {
    View content;
    bool is_null;  // a null pointer is no text, not even an empty one
};

// A literal and an array of characters end before their first NUL, a string and a string view do not.
template <class Kind, class T>
constexpr auto to_text(T const& source) noexcept
{
    using view = std::basic_string_view<typename Kind::character, typename Kind::traits>;
    if constexpr (std::is_array_v<T>) {
        auto const* const end =
            Kind::traits::find(source, std::extent_v<T>, typename Kind::character());
        return text<view>{view(source, end ? static_cast<std::size_t>(end - source) : std::extent_v<T>), false};
    } else if constexpr (std::is_pointer_v<T>) {
        return source ? text<view>{view(source), false} : text<view>{view(), true};
    } else {
        return text<view>{view(source.data(), source.size()), false};
    }
}

template <class View>
constexpr int order_of_texts(text<View> const& a, text<View> const& b) noexcept
{
    if (a.is_null || b.is_null)
        return static_cast<int>(b.is_null) - static_cast<int>(a.is_null);
    int const order = a.content.compare(b.content);
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Which rule applies to a pair of types?

enum class comparing { integers, texts, operators };

template <class A, class B>
constexpr comparing way_to_compare() noexcept
{
    using a = std::remove_cv_t<A>;
    using b = std::remove_cv_t<B>;
    if constexpr (std::is_same_v<a, b> && !is_plain_text<a>)
        return comparing::operators;
    else if constexpr ((is_integer<a> || is_plain_enum<a>) && (is_integer<b> || is_plain_enum<b>))
        return comparing::integers;
    else if constexpr (common_text<a, b>::is_text)
        return comparing::texts;
    else
        return comparing::operators;
}

template <class A, class B>
constexpr int order_by_value(A& a, B& b) noexcept
{
    if constexpr (way_to_compare<A, B>() == comparing::integers) {
        return order_of_integers(promoted<std::remove_cv_t<A>>(a), promoted<std::remove_cv_t<B>>(b));
    } else {
        using kind = common_text<std::remove_cv_t<A>, std::remove_cv_t<B>>;
        return order_of_texts(to_text<kind>(a), to_text<kind>(b));
    }
}

// The five plain relations. `holds` uses the operator of the types only where order_by_value has no better answer.
#define OPWORD_DETAIL_RELATION(relation_name, op)                                                                      \
    struct relation_name {                                                                                             \
        template <class A, class B>                                                                                    \
        static constexpr auto by_operator(A& a, B& b) noexcept(noexcept(static_cast<bool>(a op b)))                    \
            -> decltype(static_cast<bool>(a op b))                                                                     \
        {                                                                                                              \
            return static_cast<bool>(a op b);                                                                          \
        }                                                                                                              \
        template <class A, class B>                                                                                    \
        static constexpr bool holds(A& a, B& b) noexcept(has_noexcept<A, B>())                                         \
        {                                                                                                              \
            if constexpr (way_to_compare<A, B>() == comparing::operators)                                              \
                return by_operator(a, b);                                                                              \
            else                                                                                                       \
                return order_by_value(a, b) op 0;                                                                      \
        }                                                                                                              \
        template <class A, class B>                                                                                    \
        static constexpr bool has_noexcept() noexcept                                                                  \
        {                                                                                                              \
            if constexpr (way_to_compare<A, B>() == comparing::operators)                                              \
                return noexcept(by_operator(std::declval<A&>(), std::declval<B&>()));                                  \
            else                                                                                                       \
                return true;                                                                                           \
        }                                                                                                              \
    }

OPWORD_DETAIL_RELATION(relation_equal, ==);
OPWORD_DETAIL_RELATION(relation_less, <);
OPWORD_DETAIL_RELATION(relation_less_equal, <=);
OPWORD_DETAIL_RELATION(relation_more, >);
OPWORD_DETAIL_RELATION(relation_more_equal, >=);

#undef OPWORD_DETAIL_RELATION

template <class Relation, class A, class B, class = void>
struct has_operator : std::false_type {};
template <class Relation, class A, class B>
struct has_operator<Relation, A, B,
                    std::void_t<decltype(Relation::by_operator(std::declval<A&>(), std::declval<B&>()))>>
    : std::true_type {};

template <class Relation, class A, class B>
constexpr bool can_compare() noexcept
{
    if constexpr (way_to_compare<A, B>() != comparing::operators)
        return true;
    else if constexpr (std::is_array_v<A> && std::is_array_v<B>)
        return false;  // C++ would compare the addresses
    else
        return has_operator<Relation, A, B>::value;
}

}  // namespace opword::detail

#endif
