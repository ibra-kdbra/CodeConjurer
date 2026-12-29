// std::format for texts, strong types with the tag `printable`, and enumerations of KIT_ENUM, if the standard library has <format>.
//
// The options of a text hold for texts and enumerations: std::format("{:>12}", Fruit::Pear) is "    Pear (3)". The options of a strong type are
// those of its value: std::format("{:.2f}", Meters(2.5)) is "Meters{2.50}".
#ifndef KIT_FORMAT_HPP
#define KIT_FORMAT_HPP

#include "enums.hpp"
#include "forward.hpp"
#include "strong.hpp"
#include "text.hpp"

#include <version>

#if defined(__cpp_lib_format)
#define KIT_HAS_STD_FORMAT 1

#include <concepts>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <type_traits>

template <> struct std::formatter<kit::text_view, char> : std::formatter<std::string_view, char> {};
template <std::size_t Capacity> struct std::formatter<kit::fixed_text<Capacity>, char> : std::formatter<std::string_view, char> {};
template <class... Parts> struct std::formatter<kit::text_sum<Parts...>, char> : std::formatter<std::string, char> {
    template <class Context> auto format(const kit::text_sum<Parts...>& text, Context& context) const
    {
        return std::formatter<std::string, char>::format(text.str(), context);
    }
};
template <class Range> struct std::formatter<kit::text_list<Range>, char> : std::formatter<std::string, char> {
    template <class Context> auto format(const kit::text_list<Range>& text, Context& context) const
    {
        return std::formatter<std::string, char>::format(text.str(), context);
    }
};

template <kit::inspectable_enum E> struct std::formatter<E, char> {
private:
    // A member and no base class: otherwise the text would be in quotes inside of a range.
    std::formatter<std::string, char> text_;

public:
    constexpr auto parse(std::format_parse_context& context) { return text_.parse(context); }
    template <class Context> auto format(E value, Context& context) const { return text_.format(kit::describe(value), context); }
};

template <class T>
    requires kit::has_tag<T, kit::printable>
struct std::formatter<T, char> {
private:
    using stored = std::remove_cv_t<typename T::stored_type>;
    static constexpr bool can_format = std::is_default_constructible_v<std::formatter<stored, char>>;
    std::conditional_t<can_format, std::formatter<stored, char>, std::formatter<std::string_view, char>> value_;

public:
    constexpr auto parse(std::format_parse_context& context) { return value_.parse(context); }
    template <class Context> auto format(const T& strong, Context& context) const
    {
        auto out = context.out();
        for (const char each : kit::type_name<T>())
            *out++ = each;
        *out++ = '{';
        context.advance_to(out);
        if constexpr (can_format)
            out = value_.format(strong.value(), context);
        else
            out = value_.format(std::string_view("not printable"), context);
        *out++ = '}';
        return out;
    }
};

#endif
#endif
