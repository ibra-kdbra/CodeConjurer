// Letters made of lines. Every character is a set of strokes that are drawn here, so text needs no font file and is sharp in any size.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "trig/view.hpp"

namespace trig {

/// The base line is y = 0, capital letters reach y = 7, x grows to the right.
struct Glyph {
    double width = 0;  // without the space to the next letter
    std::vector<std::vector<Point>> lines;
};

inline constexpr double unitsPerSize = 10;  // a text of size 20 has capital letters 14 high
inline constexpr double letterGap = 1.7;

/// The shape of a character; an empty box if there is none.
const Glyph& glyphFor(char32_t character);

/// Takes the next character from a text in UTF-8. Damaged bytes count as unknown characters.
char32_t nextCharacter(std::string_view& text);

/// The width of a text in the same unit as the size.
double textWidth(std::string_view text, double size);

/// Shortens a text with "..." until it fits; empty if not even that fits.
std::string fitText(std::string_view text, double size, double width);

}  // namespace trig
