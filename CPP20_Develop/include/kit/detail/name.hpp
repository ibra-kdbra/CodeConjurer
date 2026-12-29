// The name of a type as the compiler writes it.
#ifndef KIT_DETAIL_NAME_HPP
#define KIT_DETAIL_NAME_HPP

#include <cstddef>
#include <string>
#include <string_view>

namespace kit::detail {

// The names of this function for different types only differ where the type is.
template <class T> constexpr std::string_view function_name() noexcept { return __PRETTY_FUNCTION__; }

inline constexpr std::size_t name_begin = function_name<double>().rfind("double");
inline constexpr std::size_t name_rest = function_name<double>().size() - name_begin - 6;
static_assert(name_begin != std::string_view::npos, "this compiler does not show the name of a type in __PRETTY_FUNCTION__");

/// With all namespaces and classes around it.
template <class T> constexpr std::string_view long_name() noexcept
{
    std::string_view name = detail::function_name<T>();
    name.remove_prefix(name_begin);
    name.remove_suffix(name_rest);
    return name;
}

/// The part behind the last "::" that is not in template arguments or in the parameters of a function.
constexpr std::string_view last_part(std::string_view name) noexcept
{
    std::size_t begin = 0;
    int depth = 0;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (c == '<' || c == '(' || c == '{')
            ++depth;
        else if (c == '>' || c == ')' || c == '}')
            --depth;
        else if (depth == 0 && c == ':' && i + 1 < name.size() && name[i + 1] == ':')
            begin = i + 2;
    }
    return name.substr(begin);
}

// UTF-8 as text of another character type, for wide streams. Bytes that are no UTF-8 become U+FFFD.
template <class Character, class Traits> std::basic_string<Character, Traits> converted_text(std::string_view text)
{
    std::basic_string<Character, Traits> result;
    if constexpr (sizeof(Character) == 1) {
        for (char each : text)
            result += static_cast<Character>(each);
    } else {
        for (std::size_t i = 0; i < text.size();) {
            const auto first = static_cast<unsigned char>(text[i++]);
            const int more = first < 0x80 ? 0 : first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : 1;
            char32_t code = more == 0 ? first : first & (0x3fu >> more);
            bool good = first < 0x80 || (first >= 0xc2 && first < 0xf5);
            for (int left = more; good && left > 0; --left) {
                good = i < text.size() && (static_cast<unsigned char>(text[i]) & 0xc0u) == 0x80;
                if (good)
                    code = code << 6 | (static_cast<unsigned char>(text[i++]) & 0x3fu);
            }
            if (!good)
                code = 0xfffd;
            if (sizeof(Character) == 2 && code > 0xffff) {
                result += static_cast<Character>(0xd800 + ((code - 0x10000) >> 10));
                result += static_cast<Character>(0xdc00 + ((code - 0x10000) & 0x3ff));
            } else {
                result += static_cast<Character>(code);
            }
        }
    }
    return result;
}

} // namespace kit::detail

#endif
