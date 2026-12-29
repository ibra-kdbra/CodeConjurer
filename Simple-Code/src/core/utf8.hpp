// Conversion between UTF-8 and code points.
#pragma once

#include <cstddef>
#include <string>

namespace algo {

constexpr std::size_t kUtf8Good = static_cast<std::size_t>(-1);

// Appends the code points of text to result. Returns kUtf8Good, or the offset of
// the first byte that is not valid (surrogates and overlong forms are not valid).
std::size_t decodeUtf8(const std::string& text, std::u32string& result);

std::string encodeUtf8(const std::u32string& text);
std::string encodeUtf8(char32_t character);

} // namespace algo
