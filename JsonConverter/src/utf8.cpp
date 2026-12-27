#include "utf8.hpp"

namespace jsonconverter::utf8 {

Decoded decode(const char* at, const char* end) noexcept {
    const auto byte = [at](std::size_t index) { return static_cast<unsigned char>(at[index]); };
    const unsigned first = byte(0);
    if (first < 0x80) {
        return {true, 1, static_cast<char32_t>(first)};
    }

    // The first byte determines the length and the range of the second byte. The narrower ranges
    // exclude overlong forms (E0, F0), surrogates (ED) and values above U+10FFFF (F4).
    std::size_t length = 0;
    unsigned low = 0x80;
    unsigned high = 0xBF;
    char32_t character = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        length = 2;
        character = first & 0x1FU;
    } else if (first >= 0xE0 && first <= 0xEF) {
        length = 3;
        character = first & 0x0FU;
        low = first == 0xE0 ? 0xA0 : low;
        high = first == 0xED ? 0x9F : high;
    } else if (first >= 0xF0 && first <= 0xF4) {
        length = 4;
        character = first & 0x07U;
        low = first == 0xF0 ? 0x90 : low;
        high = first == 0xF4 ? 0x8F : high;
    } else {
        return {false, 1, U'\uFFFD'};
    }

    const auto available = static_cast<std::size_t>(end - at);
    for (std::size_t index = 1; index < length; ++index) {
        if (index >= available || byte(index) < low || byte(index) > high) {
            return {false, index, U'\uFFFD'};
        }
        character = (character << 6U) | (byte(index) & 0x3FU);
        low = 0x80;
        high = 0xBF;
    }
    return {true, length, character};
}

void append(std::string& text, char32_t character) {
    const auto put = [&text](char32_t byte) { text.push_back(static_cast<char>(static_cast<unsigned char>(byte))); };
    if (character < 0x80) {
        put(character);
    } else if (character < 0x800) {
        put(0xC0U | (character >> 6U));
        put(0x80U | (character & 0x3FU));
    } else if (character < 0x10000) {
        put(0xE0U | (character >> 12U));
        put(0x80U | ((character >> 6U) & 0x3FU));
        put(0x80U | (character & 0x3FU));
    } else {
        put(0xF0U | (character >> 18U));
        put(0x80U | ((character >> 12U) & 0x3FU));
        put(0x80U | ((character >> 6U) & 0x3FU));
        put(0x80U | (character & 0x3FU));
    }
}

std::size_t find_invalid(std::string_view text) noexcept {
    const char* const end = text.data() + text.size();
    for (const char* at = text.data(); at != end;) {
        const Decoded next = decode(at, end);
        if (!next.valid) {
            return static_cast<std::size_t>(at - text.data());
        }
        at += next.length;
    }
    return std::string_view::npos;
}

}  // namespace jsonconverter::utf8
