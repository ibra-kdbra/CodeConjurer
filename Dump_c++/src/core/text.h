// Small helpers that turn values and untrusted text into something that is safe to print.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace abidump {

/// `0x1f40`: lower case, no leading zeros. Used in messages and for addresses inside a row.
std::string hex(std::uint64_t value);

/// `0x0000000000001F40`: 16 upper case digits, the fixed-width form of the listings.
std::string wide_hex(std::uint64_t value);

/// Text from a file, made harmless for a terminal: control characters (also the C1 range U+0080 to U+009F)
/// and bytes that are not UTF-8 become `\xHH`, everything else stays as it is.
std::string printable(std::string_view text);

/// A JSON string with its quotation marks. Control characters use the escapes of JSON; bytes that are not UTF-8
/// cannot be expressed in JSON and are written as the four characters `\xHH`.
std::string json_string(std::string_view text);

/// Length in bytes of the valid UTF-8 sequence at the start of `text`, 0 if there is none.
/// `code_point` receives the character.
std::size_t utf8_sequence(std::string_view text, char32_t& code_point);

/// `1 entry`, `2 entries`.
std::string counted(std::uint64_t number, std::string_view one, std::string_view many);

inline bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

inline bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace abidump
