#ifndef JSONCONVERTER_SRC_UTF8_HPP
#define JSONCONVERTER_SRC_UTF8_HPP

#include <cstddef>
#include <string>
#include <string_view>

namespace jsonconverter::utf8 {

/// The character at the start of a text.
struct Decoded {
    bool valid;
    /// Valid: the length of the character. Otherwise: the bytes to skip, which are those that could
    /// have started a character, but at least one. The Unicode standard recommends one U+FFFD for
    /// each such group.
    std::size_t length;
    char32_t character;  // U+FFFD if not valid
};

/// `at` must be in front of `end`.
Decoded decode(const char* at, const char* end) noexcept;

void append(std::string& text, char32_t character);

inline constexpr std::string_view replacement = "\xEF\xBF\xBD";  // U+FFFD

inline bool is_continuation(char byte) noexcept {
    return (static_cast<unsigned char>(byte) & 0xC0U) == 0x80U;
}

/// Where the first byte is that is not UTF-8, or npos.
std::size_t find_invalid(std::string_view text) noexcept;

}  // namespace jsonconverter::utf8

#endif
