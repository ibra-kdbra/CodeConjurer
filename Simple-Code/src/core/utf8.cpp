#include "core/utf8.hpp"

namespace algo {

std::size_t decodeUtf8(const std::string& text, std::u32string& result) {
    std::size_t at = 0;
    while (at < text.size()) {
        const unsigned char first = static_cast<unsigned char>(text[at]);
        std::size_t length = 1;
        char32_t value = first;
        char32_t smallest = 0;
        if (first >= 0xF0 && first <= 0xF4) {
            length = 4;
            value = first & 0x07u;
            smallest = 0x10000;
        } else if (first >= 0xE0 && first < 0xF0) {
            length = 3;
            value = first & 0x0Fu;
            smallest = 0x800;
        } else if (first >= 0xC2 && first < 0xE0) {
            length = 2;
            value = first & 0x1Fu;
            smallest = 0x80;
        } else if (first >= 0x80) {
            return at;
        }
        if (text.size() - at < length) return at;
        for (std::size_t i = 1; i < length; ++i) {
            const unsigned char next = static_cast<unsigned char>(text[at + i]);
            if ((next & 0xC0u) != 0x80u) return at;
            value = (value << 6) | (next & 0x3Fu);
        }
        if (value < smallest || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return at;
        result += value;
        at += length;
    }
    return kUtf8Good;
}

std::string encodeUtf8(char32_t c) {
    std::string out;
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

std::string encodeUtf8(const std::u32string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char32_t c : text) out += encodeUtf8(c);
    return out;
}

} // namespace algo
