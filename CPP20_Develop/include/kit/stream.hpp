// Output to streams, for std::ostream and std::wostream:
//
//   text_view, fixed_text, concat, join     their characters (only std::ostream)
//   strong types with the tag `printable`   Meters{2.5}
//   tuple                                   [1; y]
//   optional, compact_optional              5, or none
//   variant                                 <4>, or <> without a value
//   sparse_record                           {5; abc}, the values that are there
//   nothing                                 the sign for the empty set, U+2205
//
// Width, fill and alignment hold for the whole text, as they do for a std::string. Numbers with 8 bits inside of these types are numbers and
// no characters. Enumerations of KIT_ENUM do not need this header: "Pear (3)", or "[unknown] (5)".
#ifndef KIT_STREAM_HPP
#define KIT_STREAM_HPP

#include "forward.hpp"
#include "strong.hpp"
#include "types.hpp"

#include <concepts>
#include <cstddef>
#include <ios>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace kit {
namespace detail {

template <class T, class Character, class Traits>
concept streamable = requires(std::basic_ostream<Character, Traits>& out, const T& value) { out << value; };

// If a width is set, the text is made in memory first and then written like a string, so that the width holds for all of it.
template <class Character, class Traits, class Write>
std::basic_ostream<Character, Traits>& as_one_field(std::basic_ostream<Character, Traits>& out, Write&& write)
{
    if (out.width() == 0) {
        write(out);
        return out;
    }
    std::basic_ostringstream<Character, Traits> text;
    text.flags(out.flags());
    text.precision(out.precision());
    text.fill(out.fill());
    text.imbue(out.getloc());
    write(text);
    return out << text.str();
}

template <class Character, class Traits, class T> void write_element(std::basic_ostream<Character, Traits>& out, const T& value)
{
    if constexpr (std::same_as<T, signed char> || std::same_as<T, unsigned char>)
        out << static_cast<int>(value);
    else
        out << value;
}

} // namespace detail

template <class Traits, class Text>
    requires std::same_as<Text, text_view>
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& out, const Text& text)
{
    return out << std::basic_string_view<char, Traits>(text.data(), text.size());
}
template <class Traits, std::size_t Capacity>
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& out, const fixed_text<Capacity>& text)
{
    return out << std::basic_string_view<char, Traits>(text.data(), text.size());
}
template <class Traits, class... Parts>
std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& out, const text_sum<Parts...>& text)
{
    return out << std::string_view(text.str());
}
template <class Traits, class Range> std::basic_ostream<char, Traits>& operator<<(std::basic_ostream<char, Traits>& out, const text_list<Range>& text)
{
    return out << std::string_view(text.str());
}

template <class Character, class Traits>
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const nothing&)
{
    if constexpr (sizeof(Character) == 1)
        return out << "\xe2\x88\x85"; // UTF-8
    else
        return detail::as_one_field(out, [](auto& target) { target.put(static_cast<Character>(0x2205)); });
}

template <class Character, class Traits, class... Ts>
    requires(detail::all<detail::streamable<Ts, Character, Traits>...>)
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const tuple<Ts...>& values)
{
    return detail::as_one_field(out, [&](auto& target) {
        target << '[';
        [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
            detail::run({(target << (Positions == 0 ? "" : "; "), detail::write_element(target, values.template raw<Positions>()), true)..., true});
        }(std::index_sequence_for<Ts...>{});
        target << ']';
    });
}

template <class Character, class Traits, class Optional>
    requires(detail::is_optional<Optional> && detail::streamable<typename Optional::value_type, Character, Traits>)
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const Optional& value)
{
    if (!value.has_value())
        return out << "none";
    detail::write_element(out, *value);
    return out;
}

template <class Character, class Traits, class... Ts>
    requires(detail::all<detail::streamable<Ts, Character, Traits>...>)
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const variant<Ts...>& value)
{
    return detail::as_one_field(out, [&](auto& target) {
        target << '<';
        if (!value.is_valueless())
            detail::with_position<0, sizeof...(Ts)>(value.position(),
                                                    [&](auto position) { detail::write_element(target, value.template raw<position>()); });
        target << '>';
    });
}

template <class Character, class Traits, class... Ts>
    requires(detail::all<detail::streamable<Ts, Character, Traits>...>)
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const sparse_record<Ts...>& values)
{
    return detail::as_one_field(out, [&](auto& target) {
        const char* before = "";
        target << '{';
        values.for_each([&](const auto& value) {
            target << before;
            detail::write_element(target, value);
            before = "; ";
        });
        target << '}';
    });
}

template <class Character, class Traits, class T>
    requires has_tag<T, printable>
std::basic_ostream<Character, Traits>& operator<<(std::basic_ostream<Character, Traits>& out, const T& value)
{
    return detail::as_one_field(out, [&](auto& target) {
        target << detail::converted_text<Character, Traits>(type_name<T>()) << '{';
        if constexpr (detail::streamable<typename T::stored_type, Character, Traits>)
            detail::write_element(target, value.value());
        else
            target << "not printable";
        target << '}';
    });
}

} // namespace kit

#endif
