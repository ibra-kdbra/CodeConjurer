// A picture as a list of simple things, which can then be turned into pixels or into an SVG file.
#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "trig/curve.hpp"
#include "trig/view.hpp"

namespace trig {

struct Colour {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    double alpha = 1;

    Colour faded(double by) const { return {red, green, blue, alpha * by}; }
};

/// Lines of the same colour. Where they cross or overlap themselves the colour does not become stronger. A line of one point is a disc.
struct Stroke {
    std::vector<Line> lines;
    double width = 1;
    Colour colour;
    double dash = 0;  // length of the pieces and of the gaps; 0 is a full line
    Rect clip;        // whole pixels
};

/// A filled rectangle.
struct Box {
    Rect area;  // rounded to whole pixels
    Colour colour;
};

/// One line of text. (x, y) is the left end of the base line.
struct Label {
    double x = 0;
    double y = 0;
    double size = 15;
    std::string text;
    Colour colour;

    /// The room that the text takes, from the top of the capital letters to the base line, a little larger on all sides.
    Rect room() const;
};

using Item = std::variant<Stroke, Box, Label>;

struct Drawing {
    int width = 0;
    int height = 0;
    Colour background;
    std::vector<Item> items;

    Rect whole() const { return {0, 0, static_cast<double>(width), static_cast<double>(height)}; }
};

/// How bright a colour looks, from 0 to 1, and the contrast of two colours from 1 to 21, as the guidelines for accessible web pages define it.
double luminance(Colour colour);
double contrast(Colour a, Colour b);

/// The lines of a text, for drawing it with the given thickness of strokes.
std::vector<Line> linesOfText(const Label& label);
double thicknessOfText(double size);

/// Cuts the straight line from a to b into dashes.
std::vector<Line> dashes(const Line& line, double length);

}  // namespace trig
