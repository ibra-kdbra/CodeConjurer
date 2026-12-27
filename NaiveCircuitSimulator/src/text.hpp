#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nodewise::detail {

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }
inline char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// Characters allowed in the names of parts, nodes, models and parameters.
bool is_name_character(char c);

// Length in bytes of the well-formed UTF-8 character at the start of `text`, 0 when there is none.
std::size_t character_length(std::string_view text);

// Whether a character may be sent to a terminal: no control characters, nothing that hides or reorders text.
bool is_printable(std::string_view character);

// The text with everything that is not printable written as \xNN.
std::string printable(std::string_view text);

// The word in single quotes for a message: printable, and shortened when it is long.
std::string quote(std::string_view word);

// "'a', 'b' and 'c'", or the first ones and "4 more".
std::string list_names(const std::vector<std::string>& names);

}  // namespace nodewise::detail
