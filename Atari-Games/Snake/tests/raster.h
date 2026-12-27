#pragma once

#include "drawing.h"

#include <algorithm>
#include <cmath>
#include <vector>

/// Paints shapes into memory, the way a window would do it. Tests look at the pixels.
class Raster {
public:
    Raster(int width, int height) : width_(width), height_(height), pixels_(static_cast<std::size_t>(width * height)) {}

    void paint(const snake::Canvas& canvas)
    {
        for (const snake::Shape& shape : canvas.shapes())
            paint(shape);
    }

    snake::Colour at(int x, int y) const { return pixels_.at(static_cast<std::size_t>(y * width_ + x)); }
    snake::Colour at(const snake::Rectangle& area, float part_x, float part_y) const
    {
        return at(static_cast<int>(area.x + area.width * part_x), static_cast<int>(area.y + area.height * part_y));
    }

    int count(const snake::Rectangle& area, snake::Colour colour) const
    {
        int result = 0;
        for (int y = 0; y < height_; ++y)
            for (int x = 0; x < width_; ++x)
                if (area.contains(static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F) && at(x, y) == colour)
                    ++result;
        return result;
    }

private:
    void paint(const snake::Shape& shape)
    {
        float left = 1e9F, right = -1e9F, top = 1e9F, bottom = -1e9F;
        for (const snake::Point& point : shape.corners) {
            left = std::min(left, point.x);
            right = std::max(right, point.x);
            top = std::min(top, point.y);
            bottom = std::max(bottom, point.y);
        }
        const int first_x = std::max(0, static_cast<int>(left)), last_x = std::min(width_ - 1, static_cast<int>(right));
        const int first_y = std::max(0, static_cast<int>(top)), last_y = std::min(height_ - 1, static_cast<int>(bottom));
        for (int y = first_y; y <= last_y; ++y)
            for (int x = first_x; x <= last_x; ++x)
                if (inside(shape, static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F))
                    mix(pixels_[static_cast<std::size_t>(y * width_ + x)], shape.colour);
    }

    static bool inside(const snake::Shape& shape, float x, float y)
    {
        int positive = 0, negative = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const snake::Point a = shape.corners[i], b = shape.corners[(i + 1) % 4];
            const float side = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
            positive += side > 0;
            negative += side < 0;
        }
        return positive == 0 || negative == 0;
    }

    static void mix(snake::Colour& below, snake::Colour above)
    {
        const auto part = [&](std::uint8_t b, std::uint8_t a) {
            return static_cast<std::uint8_t>((a * above.opacity + b * (255 - above.opacity)) / 255);
        };
        below = {part(below.red, above.red), part(below.green, above.green), part(below.blue, above.blue), 255};
    }

    int width_, height_;
    std::vector<snake::Colour> pixels_;
};
