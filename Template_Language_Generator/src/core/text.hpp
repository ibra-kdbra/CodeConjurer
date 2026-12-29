// Small helpers for text. None of them depends on the locale.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cgen {

bool is_letter(char c);
bool is_digit(char c);
bool is_blank(char c);  // space, tab, carriage return

std::string to_lower(std::string_view text);
std::string to_upper(std::string_view text);
std::string_view trim(std::string_view text);

// Text for messages: in quotes, with control characters and broken UTF-8 as \x1b.
std::string quoted(std::string_view text);
// The same without quotes, for paths.
std::string printable(std::string_view text);

// Checks a line that a person has typed: valid UTF-8, no control characters, not too long.
// Returns the reason why it cannot be used.
std::optional<std::string> problem_with_line(std::string_view text, std::size_t max_bytes);

}  // namespace cgen
