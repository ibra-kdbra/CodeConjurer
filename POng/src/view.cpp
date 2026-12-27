#include "view.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pong {
namespace {

// Beginning and length in pixels of the part from `begin` to `end` of a way with the length `units`.
std::pair<int, int> toPixels(double begin, double end, double units, int pixels) {
    if (end <= 0 || begin >= units) {
        return {0, 0};
    }
    const auto convert = [&](double place) {
        return static_cast<int>(std::lround(std::clamp(place / units, 0.0, 1.0) * pixels));
    };
    const int first = std::min(convert(begin), pixels - 1);
    return {first, std::max(1, convert(end) - first)};
}

} // namespace

PixelBox fitField(int windowWidth, int windowHeight) {
    const double scale = std::min(windowWidth / kFieldWidth, windowHeight / kFieldHeight);
    PixelBox field;
    field.width = std::max(1, static_cast<int>(std::lround(kFieldWidth * scale)));
    field.height = std::max(1, static_cast<int>(std::lround(kFieldHeight * scale)));
    field.x = (windowWidth - field.width) / 2;
    field.y = (windowHeight - field.height) / 2;
    return field;
}

PixelBox toPixels(const PixelBox& field, const Shape& shape) {
    const auto [left, width] = toPixels(shape.x, shape.x + shape.width, kFieldWidth, field.width);
    const auto [top, height] = toPixels(shape.y, shape.y + shape.height, kFieldHeight, field.height);
    return {field.x + left, field.y + top, width, height};
}

double toFieldHeight(const PixelBox& field, double row) {
    return std::clamp((row - field.y) / field.height * kFieldHeight, 0.0, kFieldHeight);
}

} // namespace pong
