#include "canvas.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hangman {
namespace {

float roundedBoxDistance(const Box& box, float radius, float x, float y) {
    const Point centre = box.centre();
    const float dx = std::abs(x - centre.x) - box.width / 2 + radius;
    const float dy = std::abs(y - centre.y) - box.height / 2 + radius;
    const float outside = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f));
    return outside + std::min(std::max(dx, dy), 0.0f) - radius;
}

float squaredDistance(Point from, Point to, float x, float y) {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float squared = dx * dx + dy * dy;
    const float along = squared > 0 ? std::clamp(((x - from.x) * dx + (y - from.y) * dy) / squared, 0.0f, 1.0f) : 0;
    const float ex = x - from.x - along * dx;
    const float ey = y - from.y - along * dy;
    return ex * ex + ey * ey;
}

} // namespace

Box Box::shrunk(float by) const {
    return {x + by, y + by, std::max(0.0f, width - 2 * by), std::max(0.0f, height - 2 * by)};
}

Canvas::Canvas(int width, int height)
    : width_(std::max(width, 1)), height_(std::max(height, 1)),
      pixels_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4, 255) {}

Color Canvas::at(int x, int y) const {
    const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)) * 4;
    return {pixels_[i], pixels_[i + 1], pixels_[i + 2]};
}

void Canvas::clear(Color color) {
    for (std::size_t i = 0; i < pixels_.size(); i += 4) {
        pixels_[i] = color.red;
        pixels_[i + 1] = color.green;
        pixels_[i + 2] = color.blue;
    }
}

template <typename Distance> void Canvas::paint(const Box& area, Color color, Distance distance) {
    const auto clamped = [](float value, int limit) {
        return static_cast<int>(std::clamp(value, 0.0f, static_cast<float>(limit)));
    };
    const int left = clamped(std::floor(area.x) - 1, width_);
    const int right = clamped(std::ceil(area.right()) + 1, width_);
    const int top = clamped(std::floor(area.y) - 1, height_);
    const int bottom = clamped(std::ceil(area.bottom()) + 1, height_);
    for (int y = top; y < bottom; ++y) {
        std::size_t i =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(left)) * 4;
        for (int x = left; x < right; ++x, i += 4) {
            const float cover = 0.5f - distance(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            if (cover <= 0) {
                continue;
            }
            const int share = cover >= 1 ? 256 : static_cast<int>(cover * 256);
            const auto mix = [share](std::uint8_t& below, std::uint8_t above) {
                below = static_cast<std::uint8_t>((below * (256 - share) + above * share) / 256);
            };
            mix(pixels_[i], color.red);
            mix(pixels_[i + 1], color.green);
            mix(pixels_[i + 2], color.blue);
        }
    }
}

void Canvas::box(const Box& box, Color color, float cornerRadius) {
    const float radius = std::min({cornerRadius, box.width / 2, box.height / 2});
    paint(box, color, [&](float x, float y) { return roundedBoxDistance(box, radius, x, y); });
}

void Canvas::frame(const Box& box, float thickness, Color color, float cornerRadius) {
    const float radius = std::min({cornerRadius, box.width / 2, box.height / 2});
    paint(box, color, [&](float x, float y) {
        const float distance = roundedBoxDistance(box, radius, x, y);
        return std::max(distance, -distance - thickness);
    });
}

void Canvas::path(const std::vector<Point>& points, float thickness, Color color) {
    if (points.empty()) {
        return;
    }
    const float radius = thickness / 2;
    float left = points[0].x;
    float right = left;
    float top = points[0].y;
    float bottom = top;
    for (const Point& p : points) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    }
    const Box area{left - radius, top - radius, right - left + thickness, bottom - top + thickness};
    paint(area, color, [&](float x, float y) {
        float nearest = std::numeric_limits<float>::max(); // squared
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            nearest = std::min(nearest, squaredDistance(points[i], points[i + 1], x, y));
        }
        if (points.size() == 1) {
            nearest = squaredDistance(points[0], points[0], x, y);
        }
        return std::sqrt(nearest) - radius;
    });
}

void Canvas::disc(Point centre, float radius, Color color) {
    path({centre}, 2 * radius, color);
}

} // namespace hangman
