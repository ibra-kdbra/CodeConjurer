#include "term/canvas.hpp"

#include <algorithm>

#include "term/text.hpp"

namespace term {

Canvas::Canvas(int rows, int columns)
    : rows_(std::max(rows, 0)),
      columns_(std::max(columns, 0)),
      cells_(static_cast<std::size_t>(rows_) * static_cast<std::size_t>(columns_)) {}

Cell& Canvas::cell(int row, int column) {
    return cells_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column)];
}

const Cell& Canvas::at(int row, int column) const { return const_cast<Canvas*>(this)->cell(row, column); }

void Canvas::put(int row, int column, std::string glyph, int width, Style style) {
    // Half of a wide character must not remain when the other half is overwritten.
    if (cell(row, column).width == 0) cell(row, column - 1) = Cell{" ", 1, cell(row, column - 1).style};
    const int last = column + width - 1;
    if (cell(row, last).width == 2 && last + 1 < columns_) cell(row, last + 1) = Cell{" ", 1, cell(row, last).style};

    cell(row, column) = Cell{std::move(glyph), width, style};
    if (width == 2) cell(row, column + 1) = Cell{"", 0, style};
}

int Canvas::write(int row, int column, std::string_view text, Style style, int most_columns) {
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) return column;
    const int end = most_columns < columns_ - column ? column + std::max(most_columns, 0) : columns_;
    UnitReader reader(text);
    while (const auto unit = reader.next()) {
        if (unit->width <= 2) {
            if (column + unit->width > end) break;
            put(row, column, unit->shown, unit->width, style);
            column += unit->width;
            continue;
        }
        // A replacement such as <U+202E> consists of ordinary characters, one per cell.
        for (const char letter : unit->shown) {
            if (column >= end) return column;
            put(row, column++, std::string(1, letter), 1, style);
        }
    }
    return column;
}

void Canvas::fill(int row, int column, int count, std::string_view glyph, Style style) {
    if (row < 0 || row >= rows_) return;
    const int end = std::min(count < columns_ ? column + count : columns_, columns_);
    for (int at = std::max(column, 0); at < end; ++at) put(row, at, std::string(glyph), 1, style);
}

void Canvas::restyle(int row, int column, int count, Style style) {
    if (row < 0 || row >= rows_) return;
    const int end = std::min(count < columns_ ? column + count : columns_, columns_);
    for (int at = std::max(column, 0); at < end; ++at) cell(row, at).style = style;
}

std::string Canvas::text(int row) const {
    std::string out;
    for (int column = 0; column < columns_; ++column) out += at(row, column).glyph;
    out.erase(out.find_last_not_of(' ') + 1);
    return out;
}

void Canvas::reduce_to_ascii() {
    for (Cell& cell : cells_) {
        const bool plain = std::all_of(cell.glyph.begin(), cell.glyph.end(),
                                       [](char c) { return static_cast<unsigned char>(c) < 0x80; });
        if (plain && cell.width == 1) continue;
        cell.glyph = "?";
        cell.width = 1;
    }
}

}  // namespace term
