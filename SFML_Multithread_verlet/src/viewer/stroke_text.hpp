#pragma once

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace verlet::viewer {

/// A straight line on the screen, in pixels.
struct Stroke {
    float x1, y1, x2, y2;
};

/// Characters made of straight lines on a grid 4 units wide and 6 high, so that no font file is needed. Small letters
/// look like capitals; a character without a shape becomes an empty box.
constexpr int glyph_width = 4;
constexpr int glyph_height = 6;
constexpr int glyph_advance = 6;  // from one character to the next
constexpr int line_advance = 11;  // from one line to the next

/// The lines that write `text` with its upper left corner at (x, y). `unit` is the size of one grid unit in pixels.
/// '\n' starts a new line.
std::vector<Stroke> strokes_of(std::string_view text, float x, float y, float unit);

struct Corner {
    float x, y;
};

/// The rectangle that a pen of this thickness paints along a stroke, corner by corner. It reaches half a thickness
/// over both ends, so that strokes meet without a gap.
std::array<Corner, 4> outline_of(const Stroke& stroke, float thickness);

/// How much smaller a text has to be drawn to fit into a window. Never below a half, because nobody could read it: in a
/// tiny window the beginning of the text is worth more than all of it.
inline float scale_to_fit(float width, float height, float window_width, float window_height) {
    return std::clamp(std::min(window_width / width, window_height / height), 0.5f, 1.0f);
}

}  // namespace verlet::viewer
