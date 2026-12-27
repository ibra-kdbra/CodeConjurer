#include "base/source.h"

#include "base/fault.h"
#include "base/unicode.h"

#include <algorithm>
#include <limits>

namespace jsteps {

namespace {

// Length in bytes of the line end at text[at], or 0 if there is none.
std::size_t lineEndLength(std::string_view text, std::size_t at) {
    const char c = text[at];
    if (c == '\n') {
        return 1;
    }
    if (c == '\r') {
        return at + 1 < text.size() && text[at + 1] == '\n' ? 2 : 1;
    }
    const std::string_view three = text.substr(at, 3);
    return three == "\xE2\x80\xA8" || three == "\xE2\x80\xA9" ? 3 : 0;
}

}  // namespace

SourceText::SourceText(std::string name, std::string text) : name_(std::move(name)), bytes_(std::move(text)) {
    if (bytes_.size() >= std::numeric_limits<std::uint32_t>::max()) {
        throw SyntaxFault("the source text is too large", {1, 1});
    }
    if (bytes_.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        start_ = 3;
    }
}

void SourceText::findLines() const {
    // The list needs four bytes per line, and a file can be nothing but line ends.
    constexpr std::size_t kMost = std::size_t{1} << 24;
    const std::string_view all = text();
    lineStarts_.push_back(0);
    for (std::size_t at = 0; at < all.size() && lineStarts_.size() <= kMost;) {
        const std::size_t length = lineEndLength(all, at);
        at += length == 0 ? 1 : length;
        if (length != 0) {
            lineStarts_.push_back(static_cast<std::uint32_t>(at));
        }
    }
    if (lineStarts_.size() <= kMost) {
        lineStarts_.push_back(static_cast<std::uint32_t>(all.size()));
    }
}

std::string_view SourceText::line(std::uint32_t number) const {
    if (lineStarts_.empty()) {
        findLines();
    }
    if (number == 0 || number >= lineStarts_.size()) {
        return {};
    }
    std::string_view line = text().substr(lineStarts_[number - 1], lineStarts_[number] - lineStarts_[number - 1]);
    for (const std::string_view ending : {"\r\n", "\n", "\r", "\xE2\x80\xA8", "\xE2\x80\xA9"}) {
        if (line.size() >= ending.size() && line.substr(line.size() - ending.size()) == ending) {
            line.remove_suffix(ending.size());
            break;
        }
    }
    return line;
}

std::string SourceText::excerpt(Position at) const {
    if (!at.known()) {
        return {};
    }
    constexpr std::size_t kBefore = 60;
    constexpr std::size_t kWidth = 100;
    const std::string_view bytes = line(at.line);
    const std::size_t target = at.column == 0 ? 0 : at.column - 1;
    const std::size_t from = target > kBefore ? target - kBefore : 0;

    std::string shown;
    std::string marker;
    if (from > 0) {
        shown = "...";
        marker = "   ";
    }
    std::size_t column = 0;
    std::size_t offset = 0;
    bool cut = false;
    while (offset < bytes.size()) {
        char32_t c = 0;
        const std::size_t length = decodeUtf8(bytes, offset, c);
        offset += length == 0 ? 1 : length;
        if (column >= from + kWidth) {
            cut = true;
            break;
        }
        if (column >= from) {
            // Control characters must not reach the terminal of the reader.
            const bool harmless = length != 0 && (c == '\t' || (c >= 0x20 && c != 0x7F && !(c >= 0x80 && c < 0xA0)));
            appendUtf8(shown, harmless ? c : kReplacement);
            if (column < target) {
                marker += c == '\t' ? '\t' : ' ';
            }
        }
        ++column;
    }
    if (cut) {
        shown += "...";
    }
    return "    " + shown + "\n    " + marker + "^\n";
}

}  // namespace jsteps
