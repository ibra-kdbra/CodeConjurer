#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "stroke_font.hpp"

namespace kfs::viewer {

struct Colour {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

struct Corner {
    float x = 0;
    float y = 0;
    Colour colour;
};

/// A picture made of coloured triangles in window pixels, three corners each. Everything else is composed of them, so
/// a picture can be made and examined without a window.
class Painting {
public:
    const std::vector<Corner>& corners() const { return corners_; }

    void triangle(Point a, Point b, Point c, Colour colour);
    void rectangle(Point corner, double width, double height, Colour colour);
    void line(Point a, Point b, double thickness, Colour colour);
    void dashed_line(Point a, Point b, double thickness, Colour colour);
    void path(const std::vector<Point>& points, double thickness, Colour colour);

    /// Outline of an ellipse whose first axis is turned by `angle`.
    void ellipse(Point centre, double axis_1, double axis_2, double angle, double thickness, Colour colour,
                 bool dashed = false);
    void disc(Point centre, double radius, Colour colour);

    void plus(Point centre, double size, double thickness, Colour colour);
    void cross(Point centre, double size, double thickness, Colour colour);

    /// Writes with the upper left corner of the first character at `corner`.
    void text(std::string_view text, Point corner, double unit, Colour colour);

private:
    std::vector<Corner> corners_;
};

}  // namespace kfs::viewer
