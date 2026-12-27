#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace snake {

struct Point {
    float x = 0;
    float y = 0;
};

struct Colour {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t opacity = 255;
};

inline bool operator==(Colour a, Colour b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.opacity == b.opacity;
}

struct Rectangle {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;

    bool contains(float px, float py) const { return px >= x && px < x + width && py >= y && py < y + height; }
};

/// Four corners in order around the shape.
struct Shape {
    std::array<Point, 4> corners;
    Colour colour;
};

/// A picture made of coloured four-cornered shapes, in pixels, later ones over earlier ones. The letters are lines as
/// well, so that no font is needed.
class Canvas {
public:
    void rectangle(const Rectangle& area, Colour colour);
    void line(Point from, Point to, float thickness, Colour colour);

    /// Writes capital letters, digits and the usual signs; other characters become a small box.
    /// (x, y) is the upper left corner.
    void text(float x, float y, float height, const std::string& text, Colour colour);
    void centred_text(float middle, float y, float height, const std::string& text, Colour colour);
    void right_text(float right, float y, float height, const std::string& text, Colour colour);
    static float text_width(float height, const std::string& text);

    const std::vector<Shape>& shapes() const { return shapes_; }

private:
    std::vector<Shape> shapes_;
};

/// How many characters a UTF-8 text has.
std::size_t character_count(const std::string& text);

} // namespace snake
