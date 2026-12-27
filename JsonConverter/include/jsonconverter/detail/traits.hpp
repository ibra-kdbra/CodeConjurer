#ifndef JSONCONVERTER_DETAIL_TRAITS_HPP
#define JSONCONVERTER_DETAIL_TRAITS_HPP

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>

namespace jsonconverter {

class Value;
class Array;
class Object;

namespace detail {

template <class T, class... Others>
inline constexpr bool is_one_of = (std::is_same_v<T, Others> || ...);

#if defined(__cpp_char8_t)
template <class T>
inline constexpr bool is_character = is_one_of<T, char, wchar_t, char16_t, char32_t, char8_t>;
#else
template <class T>
inline constexpr bool is_character = is_one_of<T, char, wchar_t, char16_t, char32_t>;
#endif

// The integers that count as numbers: all standard types up to 64 bits. bool and the character
// types are integers for the language but not for a person; std::int8_t and std::uint8_t are
// numbers here, although they are spelled signed char and unsigned char.
template <class T>
inline constexpr bool is_integer = std::is_integral_v<T> && !std::is_same_v<T, bool> && !is_character<T> &&
                                   sizeof(T) <= sizeof(std::uint64_t);

// long double is missing on purpose: the value would lose digits without a word.
template <class T>
inline constexpr bool is_floating = is_one_of<T, float, double>;

// Types a value is made from directly. The constructor takes them by deduction only, so that a
// braced list never turns into a string or an array by way of their own constructors.
template <class T>
inline constexpr bool is_simple_source =
    is_integer<T> || is_floating<T> ||
    is_one_of<T, bool, std::nullptr_t, const char*, char*, std::string, std::string_view, Array, Object>;

template <class T, class = void>
struct HasItems : std::false_type {};
template <class T>
struct HasItems<T, std::void_t<typename T::value_type, decltype(std::begin(std::declval<const T&>())),
                               decltype(std::end(std::declval<const T&>()))>> : std::true_type {};

template <class T, class = void>
struct HasNames : std::false_type {};
template <class T>
struct HasNames<T, std::void_t<typename T::key_type, typename T::mapped_type>>
    : std::is_convertible<const typename T::key_type&, std::string_view> {};

template <class T, class = void>
struct IsDictionary : std::false_type {};
template <class T>
struct IsDictionary<T, std::enable_if_t<HasItems<T>::value && HasNames<T>::value>>
    : std::is_constructible<Value, const typename T::mapped_type&> {};

template <class T, class = void>
struct IsSequence : std::false_type {};
template <class T>
struct IsSequence<T, std::enable_if_t<HasItems<T>::value && !HasNames<T>::value && !is_simple_source<T> &&
                                      !std::is_same_v<T, Value>>>
    : std::is_constructible<Value, const typename T::value_type&> {};

template <class T>
inline constexpr bool is_container = IsDictionary<T>::value || IsSequence<T>::value;

// Types a value can be read as.
template <class T>
inline constexpr bool is_target =
    is_integer<T> || is_floating<T> || is_one_of<T, bool, std::string, std::string_view, Value, Array, Object>;

// Refers to the text inside the value instead of holding a copy.
template <class T>
inline constexpr bool is_view = std::is_same_v<T, std::string_view>;

// A default given as a literal asks for a std::string.
template <class T>
using Target = std::conditional_t<is_one_of<T, const char*, char*>, std::string, T>;

// The outcome of reading a value as a C++ type.
enum class Fit { yes, wrong_kind, not_an_integer, does_not_fit };

template <class T>
constexpr std::string_view target_name() noexcept {
    if constexpr (std::is_same_v<T, bool>) {
        return "boolean";
    } else if constexpr (is_integer<T>) {
        return "integer";
    } else if constexpr (is_floating<T>) {
        return "number";
    } else if constexpr (std::is_same_v<T, Array>) {
        return "array";
    } else if constexpr (std::is_same_v<T, Object>) {
        return "object";
    } else {
        return "string";
    }
}

// An index of any integer type, so that -1 is still -1 when the error message is made.
struct Index {
    template <class T>
    constexpr explicit Index(T index) noexcept : magnitude(static_cast<std::uint64_t>(index)) {
        if constexpr (std::is_signed_v<T>) {
            if (index < 0) {
                negative = true;
                magnitude = std::uint64_t{0} - magnitude;
            }
        }
    }

    bool negative = false;
    std::uint64_t magnitude;
};

}  // namespace detail
}  // namespace jsonconverter

#endif
