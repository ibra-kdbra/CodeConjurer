// Output with the library {fmt} for texts, strong types with the tag `printable`, and enumerations of KIT_ENUM, alone and inside of ranges.
//
// The rules are those of format.hpp.
#ifndef KIT_FMT_HPP
#define KIT_FMT_HPP

#include "enums.hpp"
#include "forward.hpp"
#include "strong.hpp"
#include "text.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

#include <fmt/format.h>

template <> struct fmt::formatter<kit::text_view, char> : fmt::formatter<fmt::string_view, char> {
    template <class Context> auto format(const kit::text_view& text, Context& context) const
    {
        return fmt::formatter<fmt::string_view, char>::format(fmt::string_view(text.data(), text.size()), context);
    }
};
template <std::size_t Capacity> struct fmt::formatter<kit::fixed_text<Capacity>, char> : fmt::formatter<kit::text_view, char> {};
template <class... Parts> struct fmt::formatter<kit::text_sum<Parts...>, char> : fmt::formatter<fmt::string_view, char> {
    template <class Context> auto format(const kit::text_sum<Parts...>& text, Context& context) const
    {
        const std::string all = text.str();
        return fmt::formatter<fmt::string_view, char>::format(all, context);
    }
};
template <class Range> struct fmt::formatter<kit::text_list<Range>, char> : fmt::formatter<fmt::string_view, char> {
    template <class Context> auto format(const kit::text_list<Range>& text, Context& context) const
    {
        const std::string all = text.str();
        return fmt::formatter<fmt::string_view, char>::format(all, context);
    }
};

template <kit::inspectable_enum E> struct fmt::formatter<E, char> {
private:
    // A member and no base class: otherwise the text would be in quotes inside of a range.
    fmt::formatter<fmt::string_view, char> text_;

public:
    template <class Context> constexpr auto parse(Context& context) { return text_.parse(context); }
    template <class Context> auto format(E value, Context& context) const
    {
        const std::string all = kit::describe(value);
        return text_.format(all, context);
    }
};

template <class T>
    requires kit::has_tag<T, kit::printable>
struct fmt::formatter<T, char> {
private:
    using stored = std::remove_cv_t<typename T::stored_type>;
    static constexpr bool can_format = fmt::is_formattable<stored, char>::value;
    std::conditional_t<can_format, fmt::formatter<stored, char>, fmt::formatter<fmt::string_view, char>> value_;

public:
    template <class Context> constexpr auto parse(Context& context) { return value_.parse(context); }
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
            out = value_.format(fmt::string_view("not printable"), context);
        *out++ = '}';
        return out;
    }
};

#endif
