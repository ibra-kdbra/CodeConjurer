#include "text.hpp"

#include <algorithm>

namespace nodewise::detail {

bool is_name_character(char c) {
    return is_letter(c) || is_digit(c) || std::string_view("_+-.:/$[]").find(c) != std::string_view::npos;
}

namespace {

// Decodes the first character. Returns its length, or 0 for a byte sequence that is not valid UTF-8.
std::size_t decode(std::string_view text, std::uint32_t& code) {
    if (text.empty()) return 0;
    const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(text[i])); };
    const std::uint32_t first = byte(0);
    if (first < 0x80) {
        code = first;
        return 1;
    }
    std::size_t length = 0;
    std::uint32_t smallest = 0;
    if ((first & 0xe0) == 0xc0) {
        length = 2;
        smallest = 0x80;
        code = first & 0x1f;
    } else if ((first & 0xf0) == 0xe0) {
        length = 3;
        smallest = 0x800;
        code = first & 0x0f;
    } else if ((first & 0xf8) == 0xf0) {
        length = 4;
        smallest = 0x10000;
        code = first & 0x07;
    } else {
        return 0;
    }
    if (text.size() < length) return 0;
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xc0) != 0x80) return 0;
        code = (code << 6) | (byte(i) & 0x3f);
    }
    const bool surrogate = code >= 0xd800 && code <= 0xdfff;
    return code < smallest || code > 0x10ffff || surrogate ? 0 : length;
}

void append_escaped(std::string& out, char c) {
    constexpr char digits[] = "0123456789abcdef";
    const auto byte = static_cast<unsigned char>(c);
    out += "\\x";
    out += digits[byte >> 4];
    out += digits[byte & 15];
}

}  // namespace

std::size_t character_length(std::string_view text) {
    std::uint32_t code = 0;
    return decode(text, code);
}

bool is_printable(std::string_view character) {
    std::uint32_t code = 0;
    if (decode(character, code) == 0) return false;
    const auto between = [code](std::uint32_t low, std::uint32_t high) { return code >= low && code <= high; };
    return !(code < 0x20 || between(0x7f, 0x9f) || code == 0xad || code == 0x61c || between(0x200b, 0x200f) ||
             between(0x2028, 0x202e) || between(0x2060, 0x206f) || code == 0xfeff);
}

std::string printable(std::string_view text) {
    std::string out;
    while (!text.empty()) {
        const std::size_t length = character_length(text);
        if (length != 0 && is_printable(text.substr(0, length))) {
            out += text.substr(0, length);
            text.remove_prefix(length);
        } else {
            append_escaped(out, text.front());
            text.remove_prefix(1);
        }
    }
    return out;
}

std::string quote(std::string_view word) {
    constexpr std::size_t longest = 80;
    constexpr std::size_t kept = 30;
    if (word.size() <= longest) return "'" + printable(word) + "'";
    std::size_t head = kept;
    while (head > 0 && (static_cast<unsigned char>(word[head]) & 0xc0) == 0x80) --head;  // do not cut a character
    return "'" + printable(word.substr(0, head)) + "...' (" + std::to_string(word.size()) + " bytes)";
}

std::string list_names(const std::vector<std::string>& names) {
    constexpr std::size_t shown = 8;
    std::string text;
    const std::size_t count = names.size() <= shown + 1 ? names.size() : shown;
    for (std::size_t i = 0; i < count; ++i) {
        if (i > 0) text += i + 1 == names.size() ? " and " : ", ";
        text += quote(names[i]);
    }
    if (count < names.size()) text += " and " + std::to_string(names.size() - count) + " more";
    return text;
}

}  // namespace nodewise::detail
