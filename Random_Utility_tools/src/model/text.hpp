// Names: code page 437, and characters that would break the text around a name.
#pragma once

#include <cstddef>
#include <string>

namespace fm {

// Every byte has a character, also those below 0x20; so a name never contains a line break.
std::string fromCodePage437(const std::string& bytes);
std::string encodeUtf8(char32_t character);

// Replaces each character of `unwanted`, line breaks and other control characters by '_'.
std::string withoutCharacters(std::string text, const std::string& unwanted);

// The position of the first byte that is no UTF-8, or npos.
std::size_t findInvalidUtf8(const std::string& text, std::size_t from = 0);
// Replaces each such byte by '_'.
std::string asValidUtf8(std::string text);

// Bytes of the encoding `name` as UTF-8. Always known are utf-8, utf-16, utf-16le, utf-16be,
// ascii, latin-1, windows-1252 and cp437; others only where the C library has iconv.
// Throws UnknownEncoding, or InvalidText with the UTF-8 of the part in front of the bad byte.
struct UnknownEncoding {};
struct InvalidText {
    std::string before;
};
std::string toUtf8(const std::string& bytes, const std::string& name);

} // namespace fm
