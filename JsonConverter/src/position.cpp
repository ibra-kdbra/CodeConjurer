#include "position.hpp"

#include "utf8.hpp"

#include <algorithm>
#include <cstdio>

namespace jsonconverter {

Position position_at(std::string_view text, std::size_t offset) noexcept {
    std::string_view before = text.substr(0, offset);
    if (before.substr(0, byte_order_mark.size()) == byte_order_mark) {
        before.remove_prefix(byte_order_mark.size());  // invisible, so it is not a column
    }
    Position position;
    position.offset = offset;
    position.line = 1 + static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n'));
    if (const std::size_t line_feed = before.rfind('\n'); line_feed != std::string_view::npos) {
        before.remove_prefix(line_feed + 1);
    }
    position.column = 1 + static_cast<std::size_t>(std::count_if(
                              before.begin(), before.end(), [](char byte) { return !utf8::is_continuation(byte); }));
    return position;
}

std::string describe(std::string_view text, std::size_t offset) {
    if (offset >= text.size()) {
        return "end of text";
    }
    const char* const at = text.data() + offset;
    switch (*at) {
        case '\n': return "a line break";
        case '\t': return "a tab";
        case '\'': return "\"'\"";
        default: break;
    }
    if (*at >= ' ' && *at <= '~') {
        return std::string("'") + *at + "'";
    }
    const utf8::Decoded next = utf8::decode(at, text.data() + text.size());
    char buffer[16];
    if (next.valid) {
        std::snprintf(buffer, sizeof buffer, "U+%04X", static_cast<unsigned>(next.character));
    } else {
        std::snprintf(buffer, sizeof buffer, "byte 0x%02X", static_cast<unsigned>(static_cast<unsigned char>(*at)));
    }
    return buffer;
}

}  // namespace jsonconverter
