// Points and rectangles of the world: x to the right, y down, in pixels.
#pragma once

namespace muster {

struct Point {
    double x = 0;
    double y = 0;
    friend bool operator==(const Point&, const Point&) = default;
};

struct Rect {
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;
    double width() const { return right - left; }
    double height() const { return bottom - top; }
    friend bool operator==(const Rect&, const Rect&) = default;
};

double distance(Point a, Point b);

// Length of the polyline that starts at `from` and goes through all `corners`.
template <class Corners>
double lengthOfWay(Point from, const Corners& corners) {
    double sum = 0;
    for (const Point& corner : corners) {
        sum += distance(from, corner);
        from = corner;
    }
    return sum;
}

}  // namespace muster
