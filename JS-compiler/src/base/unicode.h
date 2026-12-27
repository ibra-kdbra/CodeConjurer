#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace jsteps {

constexpr char32_t kReplacement = 0xFFFD;

// Decodes one code point of UTF-8 at text[at]. Returns its length in bytes, or
// 0 if the bytes there are not valid (overlong forms, surrogates and values
// above U+10FFFF count as invalid). `at` must be smaller than text.size().
std::size_t decodeUtf8(std::string_view text, std::size_t at, char32_t& out);

void appendUtf8(std::string& out, char32_t codePoint);
void appendUtf16(std::u16string& out, char32_t codePoint);

// Reads the code point that starts at units[at] and moves `at` behind it. Half
// of a surrogate pair is returned as it is.
char32_t nextCodePoint(std::u16string_view units, std::size_t& at);

// A lone surrogate becomes U+FFFD.
std::string toUtf8(std::u16string_view units);
// Invalid bytes become U+FFFD.
std::u16string toUtf16(std::string_view bytes);

inline bool isHighSurrogate(char32_t c) { return c >= 0xD800 && c <= 0xDBFF; }
inline bool isLowSurrogate(char32_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

// LF, CR, U+2028 and U+2029.
bool isLineEnd(char32_t c);
// White space of ECMAScript without the line ends.
bool isBlank(char32_t c);
inline bool isTrimmed(char32_t c) { return isLineEnd(c) || isBlank(c); }

inline bool isDigit(char32_t c) { return c >= '0' && c <= '9'; }
bool isNameStart(char32_t c);
bool isNamePart(char32_t c);

// Value of a digit in a radix up to 36, or 99 for any other character.
unsigned digitValue(char32_t c);

std::u16string_view trimmed(std::u16string_view text, bool front = true, bool back = true);

}  // namespace jsteps
