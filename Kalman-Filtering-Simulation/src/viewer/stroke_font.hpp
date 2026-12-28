#pragma once

#include <string_view>
#include <vector>

namespace kfs::viewer {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

struct Stroke {
    Point from;
    Point to;
};

/// Characters made of straight lines on a grid 4 units wide and 6 high, so that no font file is needed. Small letters
/// look like capitals; a character without a shape becomes an empty box.
constexpr double glyph_width = 4;
constexpr double glyph_height = 6;
constexpr double glyph_advance = 6;  // from one character to the next
constexpr double line_advance = 10;  // from one line to the next

/// The lines that write `text` with its upper left corner at `corner`, y pointing down. `unit` is the size of one grid
/// unit. '\n' starts a new line.
std::vector<Stroke> strokes_of(std::string_view text, Point corner, double unit);

/// Number of visible characters: bytes that continue a UTF-8 character do not count.
std::size_t visible_length(std::string_view text);

}  // namespace kfs::viewer
