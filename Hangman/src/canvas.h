// A picture in memory with smooth lines and discs. The window only copies it to the screen, so everything that the
// player sees can be tested without a window.
#pragma once

#include <cstdint>
#include <vector>

namespace hangman {

struct Point {
    float x = 0;
    float y = 0;
};

struct Box {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;

    float right() const { return x + width; }
    float bottom() const { return y + height; }
    Point centre() const { return {x + width / 2, y + height / 2}; }
    bool contains(Point p) const { return p.x >= x && p.x < right() && p.y >= y && p.y < bottom(); }
    bool overlaps(const Box& other) const {
        return x < other.right() && other.x < right() && y < other.bottom() && other.y < bottom();
    }
    Box shrunk(float by) const;
};

struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
};

class Canvas {
public:
    Canvas(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }

    // Four bytes for each pixel: red, green, blue, and 255.
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }
    Color at(int x, int y) const;

    void clear(Color color);
    void box(const Box& box, Color color, float cornerRadius = 0);
    void frame(const Box& box, float thickness, Color color, float cornerRadius = 0);
    // A line through all points, with round ends and corners. It is one shape: corners do not get darker.
    void path(const std::vector<Point>& points, float thickness, Color color);
    void line(Point from, Point to, float thickness, Color color) { path({from, to}, thickness, color); }
    void disc(Point centre, float radius, Color color);

private:
    // Colours every pixel near `area` as far as distance(pixel centre) says that it lies inside: a negative
    // distance is inside, and the edge gets half tones over the width of one pixel.
    template <typename Distance> void paint(const Box& area, Color color, Distance distance);

    int width_;
    int height_;
    std::vector<std::uint8_t> pixels_;
};

} // namespace hangman
