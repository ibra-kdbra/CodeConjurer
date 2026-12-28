#include "support/virtual_terminal.hpp"

#include <algorithm>
#include <cwchar>
#include <locale.h>

#include "term/text.hpp"

namespace test {
namespace {

int columns_of(char32_t value) {
    static const locale_t locale = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    const locale_t before = uselocale(locale);
    const int width = wcwidth(static_cast<wchar_t>(value));
    uselocale(before);
    return width;
}

std::vector<int> numbers_of(const std::string& parameters) {
    std::vector<int> numbers{0};
    for (const char c : parameters) {
        if (c == ';') {
            numbers.push_back(0);
        } else if (c >= '0' && c <= '9') {
            numbers.back() = numbers.back() * 10 + (c - '0');
        }
    }
    return numbers;
}

}  // namespace

VirtualTerminal::VirtualTerminal(int rows, int columns) : rows_(rows), columns_(columns) {
    grid_ = hidden_ = blank_grid(" ");
}

VirtualTerminal::Grid VirtualTerminal::blank_grid(const std::string& glyph) const {
    Cell cell;
    cell.glyph = glyph;
    return Grid(static_cast<std::size_t>(rows_), std::vector<Cell>(static_cast<std::size_t>(columns_), cell));
}

void VirtualTerminal::resize(int rows, int columns) {
    rows_ = rows;
    columns_ = columns;
    grid_ = hidden_ = blank_grid("#");
    row_ = std::min(row_, rows - 1);
    column_ = std::min(column_, columns - 1);
}

void VirtualTerminal::put(const std::string& glyph, int width) {
    if (column_ + width > columns_) {
        if (!wraps_) {
            misplaced_.push_back("text beyond the right edge: " + glyph);
            return;
        }
        column_ = 0;
        row_ = std::min(row_ + 1, rows_ - 1);
    }
    auto& line = grid_[static_cast<std::size_t>(row_)];
    const auto at = static_cast<std::size_t>(column_);
    // A real terminal erases a wide character as soon as one half of it is overwritten.
    if (line[at].width == 0 && at > 0) line[at - 1] = Cell{" ", 1, line[at - 1].style};
    const std::size_t last = at + static_cast<std::size_t>(width) - 1;
    if (line[last].width == 2 && last + 1 < line.size()) line[last + 1] = Cell{" ", 1, line[last].style};
    line[at] = Cell{glyph, width, style_};
    if (width == 2) line[at + 1] = Cell{"", 0, style_};
    column_ += width;
}

// Adds the character to the one in front of the cursor, if a terminal would do so. The cursor stays where it is.
bool VirtualTerminal::join(const std::string& glyph, char32_t value) {
    if (!joins_ || column_ == 0) return false;
    auto& line = grid_[static_cast<std::size_t>(row_)];
    std::size_t base = static_cast<std::size_t>(column_) - 1;
    if (line[base].width == 0 && base > 0) --base;
    const std::string joiner = "\xE2\x80\x8D";
    const std::string& before = line[base].glyph;
    const bool after_joiner = before.size() > joiner.size() && before.compare(before.size() - joiner.size(), joiner.size(), joiner) == 0;
    const bool skin_colour = value >= 0x1F3FB && value <= 0x1F3FF && line[base].width == 2;
    if (!after_joiner && !skin_colour) return false;
    line[base].glyph += glyph;
    return true;
}

void VirtualTerminal::set_style(const std::string& parameters) {
    std::string codes = parameters;
    if (codes.empty() || codes == "0") {
        style_.clear();
    } else if (codes.compare(0, 2, "0;") == 0) {
        style_ = codes.substr(2);
    } else {
        errors_.push_back("a style that depends on the one before: " + codes);
    }
}

void VirtualTerminal::sequence(const std::string& parameters, char final) {
    const std::vector<int> numbers = numbers_of(parameters);
    if (final == 'm') {
        set_style(parameters);
    } else if (final == 'H') {
        const int row = std::max(numbers[0], 1);
        const int column = numbers.size() > 1 ? std::max(numbers[1], 1) : 1;
        if (row > rows_ || column > columns_) misplaced_.push_back("cursor outside: " + parameters);
        row_ = std::min(row, rows_) - 1;
        column_ = std::min(column, columns_) - 1;
    } else if (final == 'J' && parameters == "2") {
        grid_ = blank_grid(" ");
    } else if (final == 'K' && parameters.empty()) {
        auto& line = grid_[static_cast<std::size_t>(row_)];
        const auto at = static_cast<std::size_t>(column_);
        if (at < line.size() && line[at].width == 0) line[at - 1] = Cell{" ", 1, line[at - 1].style};
        for (std::size_t index = at; index < line.size(); ++index) line[index] = Cell{" ", 1, style_};
    } else if ((final == 'h' || final == 'l') && !parameters.empty() && parameters[0] == '?') {
        const bool on = final == 'h';
        switch (numbers[0]) {
            case 1049:
                if (on != alternative_) std::swap(grid_, hidden_);
                if (on) grid_ = blank_grid(" ");
                alternative_ = on;
                break;
            case 25: cursor_visible_ = on; break;
            case 7: wraps_ = on; break;
            case 2004: marks_paste_ = on; break;
            default: errors_.push_back("unknown mode " + parameters);
        }
    } else {
        errors_.push_back("unknown sequence ESC [ " + parameters + final);
    }
}

void VirtualTerminal::feed(std::string_view bytes) {
    received_ += bytes.size();
    pending_ += bytes;
    std::size_t at = 0;
    while (at < pending_.size()) {
        const char first = pending_[at];
        if (first == '\x1b') {
            if (at + 1 == pending_.size()) break;
            if (pending_[at + 1] != '[') {
                errors_.push_back(std::string("unknown sequence ESC ") + pending_[at + 1]);
                at += 2;
                continue;
            }
            std::size_t end = at + 2;
            while (end < pending_.size() && pending_[end] >= 0x20 && pending_[end] < 0x40) ++end;
            if (end == pending_.size()) break;
            sequence(pending_.substr(at + 2, end - at - 2), pending_[end]);
            at = end + 1;
        } else if (first == '\r') {
            column_ = 0;
            ++at;
        } else if (first == '\n') {
            row_ = std::min(row_ + 1, rows_ - 1);
            ++at;
        } else if (static_cast<unsigned char>(first) < 0x20 || first == 0x7f) {
            errors_.push_back("control character " + std::to_string(static_cast<int>(first)));
            ++at;
        } else {
            const auto lead = static_cast<unsigned char>(first);
            const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (at + length > pending_.size()) break;
            const term::CodePoint point = term::decode(pending_, at);
            const std::string glyph = pending_.substr(at, point.length);
            at += point.length;
            const int width = point.valid ? columns_of(point.value) : -1;
            if (width < 0) {
                errors_.push_back("a byte or character that cannot be shown");
            } else if (width > 0 && join(glyph, point.value)) {
                // It has no cell of its own.
            } else if (width > 0) {
                put(glyph, width);
            } else if (column_ > 0) {
                auto& line = grid_[static_cast<std::size_t>(row_)];
                std::size_t base = static_cast<std::size_t>(column_) - 1;
                if (line[base].width == 0) --base;
                line[base].glyph += glyph;
            }
        }
    }
    pending_.erase(0, at);
}

std::string VirtualTerminal::line(int row) const {
    std::string out;
    for (const Cell& cell : grid_[static_cast<std::size_t>(row)]) out += cell.glyph;
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
}

std::string VirtualTerminal::styled_line(int row) const {
    std::string out;
    std::string style;
    for (const Cell& cell : grid_[static_cast<std::size_t>(row)]) {
        if (cell.width != 0 && cell.style != style) {
            style = cell.style;
            out += "{" + style + "}";
        }
        out += cell.glyph;
    }
    return out;
}

std::vector<std::string> VirtualTerminal::lines() const {
    std::vector<std::string> out;
    for (int row = 0; row < rows_; ++row) out.push_back(line(row));
    return out;
}

std::vector<std::string> VirtualTerminal::styled_lines() const {
    std::vector<std::string> out;
    for (int row = 0; row < rows_; ++row) out.push_back(styled_line(row));
    return out;
}

std::string VirtualTerminal::all() const {
    std::string out;
    for (const std::string& line : lines()) out += line + "\n";
    return out;
}

}  // namespace test
