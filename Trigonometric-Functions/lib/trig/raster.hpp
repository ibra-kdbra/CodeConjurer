// Turns a drawing into pixels, in memory and without a graphics card.
#pragma once

#include <cstdint>
#include <vector>

#include "trig/drawing.hpp"

namespace trig {

/// The rows from top to top + height of a picture. Every pixel depends only on its place in the whole picture, so a large picture can be
/// painted in parts, and always looks the same.
class Raster {
public:
    Raster(int width, int height, int top = 0);

    int width() const { return width_; }
    int height() const { return height_; }

    void fill(Colour colour);
    /// Paints the items in their order; earlier contents stay below.
    void paint(const std::vector<Item>& items);
    /// Background and items.
    void paint(const Drawing& drawing);

    /// Red, green, blue and 255 for each pixel, row by row from the top.
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }
    Colour at(int x, int y) const;

    /// Takes the left part of the first picture and the right part of the second one. All three have the same size.
    void join(const Raster& left, const Raster& right, int border);

private:
    struct Span {
        int from = 0;
        int to = 0;
    };

    void add(const Stroke& stroke);
    void add(const Box& box);
    void add(const Label& label);
    void segment(Point a, Point b, double radius);
    void blend(std::size_t pixel, Colour colour, double alpha);
    void setClip(const Rect& clip);

    int width_;
    int height_;
    int top_;
    std::vector<std::uint8_t> pixels_;
    // How much of each pixel the lines of one stroke cover, and the part of each row that they touched.
    std::vector<std::uint8_t> cover_;
    std::vector<Span> touched_;
    int clipLeft_ = 0, clipRight_ = 0, clipTop_ = 0, clipBottom_ = 0;
};

}  // namespace trig
