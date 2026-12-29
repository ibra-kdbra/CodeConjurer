#include "trig/view.hpp"

#include <algorithm>
#include <cmath>

namespace trig {

namespace {

// The height has wider limits than the width, because a high and narrow window shows more of it with the same scale.
constexpr double smallestHeight = 1e-9;
constexpr double largestHeight = 1e10;
// Far from the origin neighbouring doubles are far apart. There have to be enough of them for every pixel of the height.
constexpr double finest = 1e-12;

void keepMiddle(View& view) {
    view.x = std::clamp(view.x, -farthestMiddle, farthestMiddle);
    view.y = std::clamp(view.y, -farthestMiddle, farthestMiddle);
}

}  // namespace

double Frame::pixelOfPi(double multiple) const {
    constexpr double rest = 1.2246467991473532e-16;  // pi is this much larger than the double
    return plot.x + (std::fma(multiple, pi, -left) + multiple * rest) * scaleX;
}

Frame layView(const View& view, const Rect& plot) {
    Frame frame;
    frame.plot = plot;
    frame.scaleX = std::max(plot.width, 1.0) / view.width;
    frame.scaleY = view.height ? std::max(plot.height, 1.0) / *view.height : frame.scaleX * view.stretch;
    frame.left = view.x - plot.width / 2 / frame.scaleX;
    frame.top = view.y + plot.height / 2 / frame.scaleY;
    return frame;
}

View zoomed(const View& view, const Rect& plot, Point pixel, double factorX, double factorY) {
    const Frame before = layView(view, plot);
    const double height = std::max(plot.height, 1.0) / before.scaleY;
    // A range that is already outside the limits may only come back.
    const auto limits = [](double size, double smallest, double largest) {
        return std::pair{std::min(1.0, smallest / size), std::max(1.0, largest / size)};
    };
    const auto [lowX, highX] = limits(view.width, smallestWidth, largestWidth);
    const auto [lowY, highY] = limits(height, std::max(smallestHeight, finest * std::abs(view.y)), largestHeight);
    if (factorX == factorY) {
        factorX = factorY = std::clamp(factorX, std::max(lowX, lowY), std::min(highX, highY));
    } else {
        factorX = std::clamp(factorX, lowX, highX);
        factorY = std::clamp(factorY, lowY, highY);
    }
    View after = view;
    after.width = view.width * factorX;
    if (view.height)
        after.height = *view.height * factorY;
    else
        after.stretch = view.stretch * (factorX / factorY);
    const double x = before.planeX(pixel.x);
    const double y = before.planeY(pixel.y);
    after.x = x + (view.x - x) * factorX;
    after.y = y + (view.y - y) * factorY;
    keepMiddle(after);
    return after;
}

View moved(const View& view, const Rect& plot, double pixelsX, double pixelsY) {
    const Frame frame = layView(view, plot);
    View after = view;
    after.x += pixelsX / frame.scaleX;
    after.y -= pixelsY / frame.scaleY;
    keepMiddle(after);
    return after;
}

}  // namespace trig
