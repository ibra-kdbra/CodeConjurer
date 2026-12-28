#include "painting.hpp"

#include <algorithm>
#include <cmath>

#include "kfs/angle.hpp"

namespace kfs::viewer {
namespace {

constexpr double dash = 8.0;  // pixels, as long as the gap behind it

Point on_ellipse(Point centre, double axis_1, double axis_2, double angle, double at) {
    const double u = axis_1 * std::cos(at);
    const double v = axis_2 * std::sin(at);
    return {centre.x + u * std::cos(angle) - v * std::sin(angle), centre.y + u * std::sin(angle) + v * std::cos(angle)};
}

/// So many sides that nobody sees the corners, but never an endless number.
int sides_for(double radius) {
    const double sides = 4.0 * std::sqrt(radius);
    return sides > 12.0 ? static_cast<int>(std::min(sides, 180.0)) : 12;  // 12 also for NaN
}

}  // namespace

void Painting::triangle(Point a, Point b, Point c, Colour colour) {
    // The estimate of a broken filter may not be a number. No graphics card should have to deal with that.
    if (!std::isfinite(a.x + a.y + b.x + b.y + c.x + c.y)) return;
    for (const Point p : {a, b, c}) corners_.push_back({static_cast<float>(p.x), static_cast<float>(p.y), colour});
}

void Painting::rectangle(Point corner, double width, double height, Colour colour) {
    const Point right{corner.x + width, corner.y};
    const Point below{corner.x, corner.y + height};
    triangle(corner, right, below, colour);
    triangle(right, {right.x, below.y}, below, colour);
}

void Painting::line(Point a, Point b, double thickness, Colour colour) {
    // Longer by half a thickness at both ends, so that lines meet without a gap.
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    const double half = 0.5 * thickness;
    const double dx = length > 0 ? half * (b.x - a.x) / length : half;
    const double dy = length > 0 ? half * (b.y - a.y) / length : 0.0;
    const Point a_left{a.x - dx - dy, a.y - dy + dx};
    const Point a_right{a.x - dx + dy, a.y - dy - dx};
    const Point b_left{b.x + dx - dy, b.y + dy + dx};
    const Point b_right{b.x + dx + dy, b.y + dy - dx};
    triangle(a_left, a_right, b_left, colour);
    triangle(a_right, b_right, b_left, colour);
}

void Painting::dashed_line(Point a, Point b, double thickness, Colour colour) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    const int dashes = static_cast<int>(std::clamp(length / (2.0 * dash), 1.0, 500.0));
    for (int i = 0; i < dashes; ++i) {
        const double from = static_cast<double>(i) / dashes;
        const double to = from + 0.5 / dashes;
        line({a.x + from * (b.x - a.x), a.y + from * (b.y - a.y)}, {a.x + to * (b.x - a.x), a.y + to * (b.y - a.y)},
             thickness, colour);
    }
}

void Painting::path(const std::vector<Point>& points, double thickness, Colour colour) {
    for (std::size_t i = 1; i < points.size(); ++i) line(points[i - 1], points[i], thickness, colour);
}

void Painting::ellipse(Point centre, double axis_1, double axis_2, double angle, double thickness, Colour colour,
                       bool dashed) {
    const int sides = 2 * sides_for(std::max(axis_1, axis_2));
    for (int i = 0; i < sides; i += dashed ? 2 : 1) {
        line(on_ellipse(centre, axis_1, axis_2, angle, 2 * pi * i / sides),
             on_ellipse(centre, axis_1, axis_2, angle, 2 * pi * (i + 1) / sides), thickness, colour);
    }
}

void Painting::disc(Point centre, double radius, Colour colour) {
    const int sides = sides_for(radius);
    for (int i = 0; i < sides; ++i) {
        triangle(centre, on_ellipse(centre, radius, radius, 0, 2 * pi * i / sides),
                 on_ellipse(centre, radius, radius, 0, 2 * pi * (i + 1) / sides), colour);
    }
}

void Painting::plus(Point c, double size, double thickness, Colour colour) {
    line({c.x - size, c.y}, {c.x + size, c.y}, thickness, colour);
    line({c.x, c.y - size}, {c.x, c.y + size}, thickness, colour);
}

void Painting::cross(Point c, double size, double thickness, Colour colour) {
    line({c.x - size, c.y - size}, {c.x + size, c.y + size}, thickness, colour);
    line({c.x - size, c.y + size}, {c.x + size, c.y - size}, thickness, colour);
}

void Painting::text(std::string_view text, Point corner, double unit, Colour colour) {
    for (const Stroke& stroke : strokes_of(text, corner, unit)) line(stroke.from, stroke.to, unit, colour);
}

}  // namespace kfs::viewer
