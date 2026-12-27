#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace regauto {

/// The Greek letter that stands for the empty word.
inline constexpr char32_t epsilon_letter = 0x03B5;

/// Strict decoder: overlong forms, surrogates, values above U+10FFFF and truncated sequences are an Error of kind
/// invalid_utf8 with the byte offset.
std::u32string decode_utf8(std::string_view text);

void append_utf8(std::string& out, char32_t symbol);
std::string encode_utf8(std::u32string_view symbols);

/// Whether the symbol leaves a visible mark of its own. White space, controls, invisible formatting characters,
/// combining marks and code points without a character are not printable.
bool is_printable(char32_t symbol) noexcept;

/// Letters of all scripts with their marks, digits and other numbers.
bool is_letter_or_digit(char32_t symbol) noexcept;

/// Columns that a printable symbol takes in a terminal: 2 for East Asian wide characters, otherwise 1.
std::size_t display_width(char32_t symbol) noexcept;
/// The same for a text that consists of printable symbols and spaces.
std::size_t display_width(std::string_view text);

/// The symbol itself if printable, otherwise \n \t \r \f \v, \xHH or \u{H...}.
std::string escape_symbol(char32_t symbol);

/// A word as shown to people: ε for the empty word, otherwise the symbols in double quotes, where quotes, backslashes
/// and unprintable symbols are escaped. A space stays a space.
std::string quote_word(std::u32string_view word);

} // namespace regauto
