#include "text.h"

namespace abidump {
namespace {

void append_byte_escape(std::string& out, unsigned char byte) {
    static const char digits[] = "0123456789abcdef";
    out += "\\x";
    out += digits[byte >> 4];
    out += digits[byte & 15];
}

}  // namespace

std::string hex(std::uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    std::string reversed;
    do {
        reversed += digits[value & 15];
        value >>= 4;
    } while (value != 0);
    return "0x" + std::string(reversed.rbegin(), reversed.rend());
}

std::string wide_hex(std::uint64_t value) {
    static const char digits[] = "0123456789ABCDEF";
    std::string out = "0x0000000000000000";
    for (std::size_t i = out.size(); value != 0; value >>= 4) out[--i] = digits[value & 15];
    return out;
}

std::size_t utf8_sequence(std::string_view text, char32_t& code_point) {
    if (text.empty()) return 0;
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char first = byte(0);
    if (first < 0x80) {
        code_point = first;
        return 1;
    }
    std::size_t length = 0;
    char32_t smallest = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        length = 2;
        smallest = 0x80;
        code_point = first & 0x1Fu;
    } else if (first >= 0xE0 && first <= 0xEF) {
        length = 3;
        smallest = 0x800;
        code_point = first & 0x0Fu;
    } else if (first >= 0xF0 && first <= 0xF4) {
        length = 4;
        smallest = 0x10000;
        code_point = first & 0x07u;
    } else {
        return 0;
    }
    if (text.size() < length) return 0;
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xC0u) != 0x80u) return 0;
        code_point = (code_point << 6) | (byte(i) & 0x3Fu);
    }
    const bool surrogate = code_point >= 0xD800 && code_point <= 0xDFFF;
    if (code_point < smallest || code_point > 0x10FFFF || surrogate) return 0;
    return length;
}

std::string printable(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    while (!text.empty()) {
        char32_t code_point = 0;
        const std::size_t length = utf8_sequence(text, code_point);
        const bool control = code_point < 0x20 || (code_point >= 0x7F && code_point < 0xA0);
        if (length != 0 && !control) {
            out.append(text.substr(0, length));
            text.remove_prefix(length);
            continue;
        }
        const std::size_t bytes = length == 0 ? 1 : length;
        for (std::size_t i = 0; i < bytes; ++i) append_byte_escape(out, static_cast<unsigned char>(text[i]));
        text.remove_prefix(bytes);
    }
    return out;
}

std::string json_string(std::string_view text) {
    std::string out = "\"";
    out.reserve(text.size() + 2);
    while (!text.empty()) {
        char32_t code_point = 0;
        const std::size_t length = utf8_sequence(text, code_point);
        if (length == 0) {
            out += '\\';
            append_byte_escape(out, static_cast<unsigned char>(text[0]));
            text.remove_prefix(1);
            continue;
        }
        if (code_point == '"' || code_point == '\\') {
            out += '\\';
            out += static_cast<char>(code_point);
        } else if (code_point < 0x20 || (code_point >= 0x7F && code_point < 0xA0)) {
            static const char digits[] = "0123456789abcdef";
            out += "\\u00";
            out += digits[code_point >> 4];
            out += digits[code_point & 15];
        } else {
            out.append(text.substr(0, length));
        }
        text.remove_prefix(length);
    }
    out += '"';
    return out;
}

std::string counted(std::uint64_t number, std::string_view one, std::string_view many) {
    return std::to_string(number) + " " + std::string(number == 1 ? one : many);
}

}  // namespace abidump
