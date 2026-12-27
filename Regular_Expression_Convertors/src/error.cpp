#include "regauto/error.hpp"

#include <algorithm>
#include <utility>

#include "regauto/unicode.hpp"

namespace regauto {
namespace {

// Symbols shown on either side of the marker when a text is too long for a line.
constexpr std::size_t context = 30;

/// A text as symbols. If it is not UTF-8, the symbols in front of the first bad byte, which is kept as a number like
/// <C3>, and whether there is more behind it.
struct Decoded {
    std::u32string symbols;
    std::string bad_byte;
    bool more = false;
};

Decoded decode(std::string_view text) {
    try {
        return {decode_utf8(text), "", false};
    } catch (const Error& error) {
        static constexpr char digits[] = "0123456789ABCDEF";
        const std::size_t good = error.position()->byte;
        const auto byte = static_cast<unsigned char>(text[good]);
        return {decode_utf8(text.substr(0, good)), std::string("<") + digits[byte >> 4] + digits[byte & 0xF] + ">",
                good + 1 < text.size()};
    }
}

} // namespace

bool is_limit(ErrorKind kind) noexcept {
    switch (kind) {
    case ErrorKind::repetition_limit:
    case ErrorKind::expression_limit:
    case ErrorKind::state_limit:
    case ErrorKind::transition_limit:
    case ErrorKind::memory_limit: return true;
    default: return false;
    }
}

Error::Error(ErrorKind kind, const std::string& message, std::optional<Position> position, std::string hint)
    : std::runtime_error(message), kind_(kind), position_(position), hint_(std::move(hint)) {}

std::string describe(const Error& error, std::string_view text) {
    std::string out = error.what();
    if (error.position()) {
        const std::size_t character = error.position()->character;
        out += " at character " + std::to_string(character) + "\n  ";

        const Decoded decoded = decode(text);
        const std::size_t marked = character - 1;
        const std::size_t first = marked > context ? marked - context : 0;
        const std::size_t last = std::min(decoded.symbols.size(), marked + context + 1);
        std::size_t indent = 2;
        if (first > 0) {
            out += "...";
            indent += 3;
        }
        for (std::size_t i = first; i < last; ++i) {
            const char32_t symbol = decoded.symbols[i];
            const std::string shown = symbol == U' ' ? std::string(" ") : escape_symbol(symbol);
            out += shown;
            if (i < marked) indent += display_width(shown);
        }
        const bool to_the_end = last == decoded.symbols.size();
        if (to_the_end) out += decoded.bad_byte;
        if (!to_the_end || decoded.more) out += "...";
        out += "\n" + std::string(indent, ' ') + "^";
    }
    if (!error.hint().empty()) out += "\nhint: " + error.hint();
    return out;
}

} // namespace regauto
