// Quoting of text from the observed program, which may contain anything.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace calltrace {

// Length of the valid UTF-8 sequence at the start of `text`, 0 if there is none.
std::size_t utf8Length(std::string_view text, std::uint32_t* codePoint = nullptr);
bool isValidUtf8(std::string_view text);
void appendUtf8(std::string& out, std::uint32_t codePoint);

// Contents of a literal: escapes for control characters, invalid bytes, backslash and the given quotation mark.
std::string escaped(std::string_view text, char quote);
// For names from the debug information: only what could change the terminal is escaped.
std::string harmless(std::string_view text);
// String for JSON including the quotation marks. Invalid UTF-8 must have been handled before; it becomes U+FFFD.
std::string jsonString(std::string_view text);

}  // namespace calltrace
