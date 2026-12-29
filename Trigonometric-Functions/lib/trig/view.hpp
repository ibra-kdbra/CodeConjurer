// The visible part of the plane and how it lies on the pixels.
#pragma once

#include <optional>

#include "trig/functions.hpp"

namespace trig {

struct Point {
    double x = 0;
    double y = 0;
};

struct Rect {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;

    double right() const { return x + width; }
    double bottom() const { return y + height; }
    bool contains(double px, double py) const { return px >= x && px < right() && py >= y && py < bottom(); }
    bool holds(const Rect& r) const { return r.x >= x && r.y >= y && r.right() <= right() && r.bottom() <= bottom(); }
    bool meets(const Rect& r) const { return r.x < right() && x < r.right() && r.y < bottom() && y < r.bottom(); }
    Rect grown(double by) const { return {x - by, y - by, width + 2 * by, height + 2 * by}; }
    bool empty() const { return width <= 0 || height <= 0; }
};

/// What the user chose to see. The height normally follows from the shape of the window, so that both axes have the same scale; the stretch
/// is the scale of y divided by that of x. If a height is given it stays, whatever the window looks like.
struct View {
    double x = 0;  // middle
    double y = 0;
    double width = 4 * pi;
    double stretch = 1;
    std::optional<double> height;
};

inline constexpr double smallestWidth = 1e-6;
inline constexpr double largestWidth = 1e6;
inline constexpr double farthestMiddle = 1e6;

/// A view laid out on a rectangle of pixels. y grows upwards in the plane and downwards in the picture.
struct Frame {
    Rect plot;
    double left = 0;  // the plane at the left and the upper edge
    double top = 0;
    double scaleX = 1;  // pixels for the length 1
    double scaleY = 1;

    double right() const { return left + plot.width / scaleX; }
    double bottom() const { return top - plot.height / scaleY; }
    double pixelX(double x) const { return plot.x + (x - left) * scaleX; }
    double pixelY(double y) const { return plot.y + (top - y) * scaleY; }
    /// The pixel of a multiple of pi. Far from the origin it is more exact than pixelX(), which has to begin with a rounded number.
    double pixelOfPi(double multiple) const;
    double planeX(double px) const { return left + (px - plot.x) / scaleX; }
    double planeY(double py) const { return top - (py - plot.y) / scaleY; }
};

Frame layView(const View& view, const Rect& plot);

/// Factors below 1 show less of the plane. The place under the pixel stays where it is. At the limits only as much is done as is allowed.
View zoomed(const View& view, const Rect& plot, Point pixel, double factorX, double factorY);

/// Moves the visible part by a number of pixels.
View moved(const View& view, const Rect& plot, double pixelsX, double pixelsY);

}  // namespace trig
