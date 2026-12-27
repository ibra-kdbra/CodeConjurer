#ifndef GENX_UNICODE_H
#define GENX_UNICODE_H

#include <optional>
#include <string>
#include <string_view>

namespace genx {

// Strict decoding: overlong forms, surrogates, values above U+10FFFF and cut sequences give nullopt.
std::optional<std::u32string> decodeUtf8(std::string_view text);

// Returns how many bytes of out were written (1 to 4). codePoint must be a valid scalar value.
std::size_t encodeUtf8(char32_t codePoint, char (&out)[4]) noexcept;

// False for characters that would silently damage a password: control characters, invisible ones,
// unusual spaces, and marks that merge with the character before them (a login form may normalise
// "e" + U+0301 to one character, or bring two marks in a row into another order).
bool isUsableCharacter(char32_t codePoint) noexcept;

// Characters that cannot be seen and that no spelling needs, such as the soft hyphen, the zero width space, direction
// marks and the byte order mark. Not the two zero width joiners: they are part of ordinary words in some languages.
bool isInvisibleCharacter(char32_t codePoint) noexcept;

// Control characters, C1 and the line and paragraph separators included: they can move the cursor or start a new line.
bool isControlCharacter(char32_t codePoint) noexcept;
bool isSpace(char32_t codePoint) noexcept;

// "U+20AC" style, for messages.
std::string codePointName(char32_t codePoint);

} // namespace genx

#endif
