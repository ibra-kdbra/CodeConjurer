#include "core/text.hpp"

#include <cstdio>

namespace cgen {

namespace {

// Decodes one character. Returns its length, or 0 if the bytes are not valid UTF-8.
std::size_t decode(std::string_view text, char32_t& character) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned first = byte(0);
    if (first < 0x80) {
        character = first;
        return 1;
    }
    std::size_t length = 0;
    char32_t smallest = 0;
    if (first >= 0xc2 && first <= 0xdf) {
        length = 2;
        smallest = 0x80;
        character = first & 0x1fU;
    } else if (first >= 0xe0 && first <= 0xef) {
        length = 3;
        smallest = 0x800;
        character = first & 0x0fU;
    } else if (first >= 0xf0 && first <= 0xf4) {
        length = 4;
        smallest = 0x10000;
        character = first & 0x07U;
    } else {
        return 0;
    }
    if (text.size() < length) {
        return 0;
    }
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xc0U) != 0x80U) {
            return 0;
        }
        character = (character << 6U) | (byte(i) & 0x3fU);
    }
    const bool surrogate = character >= 0xd800 && character <= 0xdfff;
    return character < smallest || character > 0x10ffff || surrogate ? 0 : length;
}

// Besides the control characters of ASCII and Latin-1, these are the line and paragraph
// separators and the marks that change the direction of the text around them: they could make
// a source file look different from what a compiler reads.
bool is_control(char32_t c) {
    return c < 0x20 || (c >= 0x7f && c <= 0x9f) || c == 0x2028 || c == 0x2029 ||
           (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
}

std::string escaped_byte(char c) {
    char text[5];
    std::snprintf(text, sizeof text, "\\x%02x", static_cast<unsigned>(static_cast<unsigned char>(c)));
    return text;
}

std::string code_point(char32_t c) {
    char text[16];
    std::snprintf(text, sizeof text, "U+%04lX", static_cast<unsigned long>(c));
    return text;
}

}  // namespace

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::string to_lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

std::string to_upper(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return result;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && is_blank(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_blank(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::string printable(std::string_view text) {
    std::string result;
    while (!text.empty()) {
        char32_t character = 0;
        std::size_t length = decode(text, character);
        if (length == 0 || is_control(character)) {
            length = length == 0 ? 1 : length;
            for (const char c : text.substr(0, length)) {
                result += escaped_byte(c);
            }
        } else {
            result += text.substr(0, length);
        }
        text.remove_prefix(length);
    }
    return result;
}

std::string quoted(std::string_view text) { return "'" + printable(text) + "'"; }

std::optional<std::string> problem_with_line(std::string_view text, std::size_t max_bytes) {
    if (text.size() > max_bytes) {
        return "it is longer than " + std::to_string(max_bytes) + " bytes";
    }
    while (!text.empty()) {
        char32_t character = 0;
        const std::size_t length = decode(text, character);
        if (length == 0) {
            return "it is not valid UTF-8";
        }
        if (is_control(character)) {
            return "it contains the control character " + code_point(character);
        }
        text.remove_prefix(length);
    }
    return std::nullopt;
}

}  // namespace cgen
