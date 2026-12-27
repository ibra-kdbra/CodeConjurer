#include "regauto/unicode.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>

#include "regauto/error.hpp"
#include "unicode_tables.hpp"

namespace regauto {
namespace {

template <std::size_t N>
bool inside(const Span (&spans)[N], char32_t symbol) {
    const Span* after = std::upper_bound(std::begin(spans), std::end(spans), symbol,
                                         [](char32_t value, const Span& span) { return value < span.first; });
    return after != std::begin(spans) && symbol <= std::prev(after)->last;
}

[[noreturn]] void reject(std::size_t character, std::size_t byte) {
    throw Error(ErrorKind::invalid_utf8, "invalid UTF-8 (byte offset " + std::to_string(byte) + ")",
                Error::Position{character, byte});
}

} // namespace

std::u32string decode_utf8(std::string_view text) {
    std::u32string symbols;
    symbols.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t start = at;
        const auto lead = static_cast<unsigned char>(text[at++]);
        if (lead < 0x80) {
            symbols.push_back(lead);
            continue;
        }
        // The smallest value a sequence of this length may have; anything below is an overlong form.
        int tail = 0;
        char32_t value = 0;
        char32_t smallest = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            tail = 1, value = lead & 0x1Fu, smallest = 0x80;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            tail = 2, value = lead & 0x0Fu, smallest = 0x800;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            tail = 3, value = lead & 0x07u, smallest = 0x10000;
        } else {
            reject(symbols.size() + 1, start);
        }
        for (; tail > 0; --tail) {
            if (at == text.size() || (static_cast<unsigned char>(text[at]) & 0xC0u) != 0x80u)
                reject(symbols.size() + 1, start);
            value = (value << 6) | (static_cast<unsigned char>(text[at++]) & 0x3Fu);
        }
        if (value < smallest || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
            reject(symbols.size() + 1, start);
        symbols.push_back(value);
    }
    return symbols;
}

void append_utf8(std::string& out, char32_t symbol) {
    const auto put = [&out](char32_t byte) { out.push_back(static_cast<char>(static_cast<unsigned char>(byte))); };
    if (symbol < 0x80) {
        put(symbol);
    } else if (symbol < 0x800) {
        put(0xC0 | (symbol >> 6));
        put(0x80 | (symbol & 0x3F));
    } else if (symbol < 0x10000) {
        put(0xE0 | (symbol >> 12));
        put(0x80 | ((symbol >> 6) & 0x3F));
        put(0x80 | (symbol & 0x3F));
    } else {
        put(0xF0 | (symbol >> 18));
        put(0x80 | ((symbol >> 12) & 0x3F));
        put(0x80 | ((symbol >> 6) & 0x3F));
        put(0x80 | (symbol & 0x3F));
    }
}

std::string encode_utf8(std::u32string_view symbols) {
    std::string out;
    out.reserve(symbols.size());
    for (char32_t symbol : symbols) append_utf8(out, symbol);
    return out;
}

bool is_printable(char32_t symbol) noexcept { return !inside(invisible_symbols, symbol) && symbol <= 0x10FFFF; }

bool is_letter_or_digit(char32_t symbol) noexcept {
    if (symbol >= 0x80) return inside(letters_and_digits, symbol);
    return (symbol >= U'0' && symbol <= U'9') || (symbol >= U'a' && symbol <= U'z') ||
           (symbol >= U'A' && symbol <= U'Z');
}

std::size_t display_width(char32_t symbol) noexcept { return inside(wide_symbols, symbol) ? 2 : 1; }

std::size_t display_width(std::string_view text) {
    std::size_t width = 0;
    for (char32_t symbol : decode_utf8(text)) width += display_width(symbol);
    return width;
}

std::string escape_symbol(char32_t symbol) {
    if (is_printable(symbol)) {
        std::string out;
        append_utf8(out, symbol);
        return out;
    }
    switch (symbol) {
    case U'\n': return "\\n";
    case U'\t': return "\\t";
    case U'\r': return "\\r";
    case U'\f': return "\\f";
    case U'\v': return "\\v";
    default: break;
    }
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (char32_t rest = symbol; rest != 0 || hex.size() < 2; rest >>= 4) hex.insert(hex.begin(), digits[rest & 0xF]);
    return hex.size() == 2 ? "\\x" + hex : "\\u{" + hex + "}";
}

std::string quote_word(std::u32string_view word) {
    std::string out;
    if (word.empty()) {
        append_utf8(out, epsilon_letter);
        return out;
    }
    out.push_back('"');
    for (char32_t symbol : word) {
        if (symbol == U'"' || symbol == U'\\') out.push_back('\\');
        out += symbol == U' ' ? std::string(" ") : escape_symbol(symbol);
    }
    out.push_back('"');
    return out;
}

} // namespace regauto
