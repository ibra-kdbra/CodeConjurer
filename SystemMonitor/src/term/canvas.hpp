// A picture in memory: rows of cells with attributes. Programs draw here; Painter brings the result to the terminal.
#pragma once

#include <climits>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace term {

enum class Color : std::uint8_t { standard, red, green, yellow, orange, blue, magenta, cyan };

struct Style {
    Color color = Color::standard;
    bool bold = false;
    bool dim = false;
    bool underline = false;
    bool reverse = false;

    bool operator==(const Style& other) const {
        return color == other.color && bold == other.bold && dim == other.dim && underline == other.underline &&
               reverse == other.reverse;
    }
    bool operator!=(const Style& other) const { return !(*this == other); }
};

struct Cell {
    std::string glyph = " ";
    int width = 1;  // 2: a wide character that also covers the cell to the right; 0: that covered cell
    Style style;

    bool operator==(const Cell& other) const {
        return width == other.width && style == other.style && glyph == other.glyph;
    }
    bool operator!=(const Cell& other) const { return !(*this == other); }
};

struct Position {
    int row = 0;
    int column = 0;
};

class Canvas {
public:
    Canvas(int rows, int columns);

    int rows() const { return rows_; }
    int columns() const { return columns_; }

    // Writes text of any origin; it passes through UnitReader, so nothing else than visible characters gets here. Text
    // that does not fit is cut, a wide character is never halved. Returns the column after the text.
    int write(int row, int column, std::string_view text, Style style = {}, int most_columns = INT_MAX);
    void fill(int row, int column, int count, std::string_view glyph, Style style = {});
    // Changes how a region looks without changing its text.
    void restyle(int row, int column, int count, Style style);

    const Cell& at(int row, int column) const;
    // A row as text, without the spaces at its end.
    std::string text(int row) const;

    void reduce_to_ascii();

    // Where the cursor blinks; without a value it is hidden.
    std::optional<Position> cursor;

private:
    Cell& cell(int row, int column);
    void put(int row, int column, std::string glyph, int width, Style style);

    int rows_;
    int columns_;
    std::vector<Cell> cells_;
};

}  // namespace term
