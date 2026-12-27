#include "base/quote.h"

#include "base/unicode.h"

namespace jsteps {

std::string quoted(std::u16string_view units) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out = "\"";
    for (std::size_t at = 0; at < units.size();) {
        const char32_t c = nextCodePoint(units, at);
        switch (c) {
            case '"': out += "\\\""; continue;
            case '\\': out += "\\\\"; continue;
            case '\n': out += "\\n"; continue;
            case '\r': out += "\\r"; continue;
            case '\t': out += "\\t"; continue;
            case '\b': out += "\\b"; continue;
            case '\f': out += "\\f"; continue;
            default: break;
        }
        const bool visible = c == ' ' || (c > 0x20 && c < 0x7F) ||
                             (c > 0xA0 && c != 0xAD && !isTrimmed(c) && !(c >= 0xD800 && c <= 0xDFFF) &&
                              !(c >= 0x200B && c <= 0x206F) && !(c >= 0xE000 && c <= 0xF8FF) && c < 0xE0000 &&
                              (c & 0xFFFE) != 0xFFFE);
        if (visible) {
            appendUtf8(out, c);
            continue;
        }
        const auto escape = [&](char32_t unit) {
            out += "\\u";
            for (int shift = 12; shift >= 0; shift -= 4) {
                out += kHex[(unit >> shift) & 15];
            }
        };
        if (c >= 0x10000) {
            escape(0xD800 + ((c - 0x10000) >> 10));
            escape(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            escape(c);
        }
    }
    return out + "\"";
}

std::string quotedUtf8(std::string_view bytes) { return quoted(toUtf16(bytes)); }

}  // namespace jsteps
