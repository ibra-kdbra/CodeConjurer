#include "base/unicode.h"

namespace jsteps {

std::size_t decodeUtf8(std::string_view text, std::size_t at, char32_t& out) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[at + i]); };
    const unsigned first = byte(0);
    if (first < 0x80) {
        out = first;
        return 1;
    }
    std::size_t length;
    char32_t smallest;
    if (first >= 0xC2 && first <= 0xDF) {
        length = 2;
        smallest = 0x80;
        out = first & 0x1F;
    } else if (first >= 0xE0 && first <= 0xEF) {
        length = 3;
        smallest = 0x800;
        out = first & 0x0F;
    } else if (first >= 0xF0 && first <= 0xF4) {
        length = 4;
        smallest = 0x10000;
        out = first & 0x07;
    } else {
        return 0;
    }
    if (text.size() - at < length) {
        return 0;
    }
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xC0) != 0x80) {
            return 0;
        }
        out = (out << 6) | (byte(i) & 0x3F);
    }
    if (out < smallest || out > 0x10FFFF || (out >= 0xD800 && out <= 0xDFFF)) {
        return 0;
    }
    return length;
}

void appendUtf8(std::string& out, char32_t c) {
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
}

void appendUtf16(std::u16string& out, char32_t c) {
    if (c < 0x10000) {
        out += static_cast<char16_t>(c);
    } else {
        c -= 0x10000;
        out += static_cast<char16_t>(0xD800 + (c >> 10));
        out += static_cast<char16_t>(0xDC00 + (c & 0x3FF));
    }
}

char32_t nextCodePoint(std::u16string_view units, std::size_t& at) {
    const char32_t unit = units[at++];
    if (isHighSurrogate(unit) && at < units.size() && isLowSurrogate(units[at])) {
        const char32_t low = units[at++];
        return 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
    }
    return unit;
}

std::string toUtf8(std::u16string_view units) {
    std::string out;
    out.reserve(units.size());
    for (std::size_t at = 0; at < units.size();) {
        const char32_t c = nextCodePoint(units, at);
        appendUtf8(out, c >= 0xD800 && c <= 0xDFFF ? kReplacement : c);
    }
    return out;
}

std::u16string toUtf16(std::string_view bytes) {
    std::u16string out;
    out.reserve(bytes.size());
    for (std::size_t at = 0; at < bytes.size();) {
        char32_t c = 0;
        const std::size_t length = decodeUtf8(bytes, at, c);
        appendUtf16(out, length == 0 ? kReplacement : c);
        at += length == 0 ? 1 : length;
    }
    return out;
}

bool isLineEnd(char32_t c) { return c == '\n' || c == '\r' || c == 0x2028 || c == 0x2029; }

bool isBlank(char32_t c) {
    if (c < 0x80) {
        return c == ' ' || c == '\t' || c == '\v' || c == '\f';
    }
    // No-break space, the "space separator" category and the byte order mark.
    return c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000 ||
           c == 0xFEFF;
}

bool isNameStart(char32_t c) {
    if (c < 0x80) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
    }
    return !isBlank(c) && !isLineEnd(c);
}

bool isNamePart(char32_t c) { return isNameStart(c) || isDigit(c); }

unsigned digitValue(char32_t c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 10;
    }
    return 99;
}

std::u16string_view trimmed(std::u16string_view text, bool front, bool back) {
    while (front && !text.empty() && isTrimmed(text.front())) {
        text.remove_prefix(1);
    }
    while (back && !text.empty() && isTrimmed(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

}  // namespace jsteps
