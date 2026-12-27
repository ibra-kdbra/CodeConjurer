// The letters of the window. Each one is described by the path of a pen, so the program needs no font file and the
// text is sharp at every size.
#pragma once

#include "canvas.h"

#include <string_view>
#include <vector>

namespace hangman {

// Sizes are the height of a capital letter. Everything of a line lies between kAbove times the size over the base
// line (capitals with two accents) and kBelow times the size under it.
constexpr float kAbove = 1.6f;
constexpr float kBelow = 0.45f;

struct Glyph {
    float advance = 0; // distance to the next letter, for the size 1
    std::vector<std::vector<Point>> strokes; // y points upwards from the base line; one point alone is a dot
};

// ASCII, Latin-1, Latin Extended-A and most of the other Latin letters with accents, Greek, Cyrillic, and the usual
// punctuation. Every other character is a box.
bool hasGlyph(char32_t character);
const Glyph& glyphFor(char32_t character);

float penThickness(float size);
float textWidth(std::u32string_view text, float size);

// `start` is the left end of the base line.
void drawText(Canvas& canvas, std::u32string_view text, Point start, float size, Color color);

// The smallest box around everything that drawText() paints, without the half tones at the edge.
Box inkBox(std::u32string_view text, Point start, float size);

} // namespace hangman
