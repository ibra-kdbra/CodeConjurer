// Letters made of lines. Every character is a set of strokes that are drawn here, so text needs no font file and is sharp in any size.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace scene {

/// A straight piece of a letter. The base line is y = 0, capital letters reach y = 7, x grows to the right.
struct Stroke {
    float x0;
    float y0;
    float x1;
    float y1;
};

struct Glyph {
    float width = 0;  // without the space to the next letter
    std::vector<Stroke> strokes;
};

/// Units of the letter grid for one size: a text of size 20 has capital letters 14 high and lines 26 apart.
constexpr double unitsPerSize = 10;
constexpr double capitalHeight = 7;
constexpr double letterGap = 1.7;
constexpr double lineDistance = 1.35;  // as a multiple of the size

/// The shape of a character. Accented Latin letters are shown without the accent, anything else unknown as an empty box.
const Glyph& glyphFor(char32_t character);

/// Takes the next character from a text in UTF-8. Damaged bytes count as unknown characters.
char32_t nextCharacter(std::string_view& text);

/// The width of a text in the same unit as the size.
double textWidth(std::string_view text, double size);

/// Shortens a text with "..." until it fits.
std::string fitText(std::string_view text, double size, double width);

/// Breaks a text into lines that fit. Words that are too long, such as the path of a file, are broken anywhere.
std::vector<std::string> wrapText(std::string_view text, double size, double width);

/// The largest size, between the two limits, in which the text broken into lines fits into a rectangle. The smallest one if none does.
double sizeThatFits(std::string_view text, double width, double height, double largest, double smallest);

}  // namespace scene
