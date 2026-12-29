// Sketch: a picture as simple shapes with colours, in the order in which they are painted.
//
// The window paints it on the screen and into a PNG file, toSvg writes it as text. So all
// three always look the same.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "pages/picture.hpp"
#include "pages/theme.hpp"

namespace algo {

struct Point {
    double x = 0, y = 0;
};

enum class Dash { Solid, Dashed, Dotted };

struct SketchItem {
    enum class Kind { Box, Ellipse, Line, Triangle, Text };
    Kind kind = Kind::Box;
    Rect area;                      // Line: from left/top to right/bottom, in any direction
    std::array<Point, 3> corners{}; // Triangle
    double radius = 0;              // Box: of its corners
    bool filled = false;
    Colour fill = 0;   // also the colour of a text
    Colour stroke = 0; // the colour of the border or line
    double strokeWidth = 0;
    Dash dash = Dash::Solid;
    std::string text; // centered in area
    double fontSize = 0;
    bool bold = false;
};

constexpr double kFontSize = 15;

struct Sketch {
    std::vector<SketchItem> items;
    Rect bounds;
    Colour background = 0;
};

Sketch makeSketch(const Picture& picture, const std::vector<NodeMark>& marks, const Theme& theme);

// A complete SVG file.
std::string toSvg(const Sketch& sketch);

// The picture `to`, but nodes that are also in `from` are still on their way: progress 0 is
// their old place, 1 the new one.
Picture between(const Picture& from, const Picture& to, double progress);

} // namespace algo
