// Numbers and predicates that everything else relies on.
//
// All coordinates are multiples of 1/1024 pixel and smaller than 2^15. A product of two differences needs at most 50 bits,
// so double arithmetic calculates the predicates below without any rounding: "touches" and "overlaps" are never confused.
#pragma once

#include <algorithm>
#include <cmath>

#include "muster/geometry.hpp"

namespace muster {

inline constexpr double tick = 1.0 / 1024;

inline double snap(double value) { return std::floor(value * 1024 + 0.5) / 1024; }
inline Point snap(Point p) { return {snap(p.x), snap(p.y)}; }

inline double squaredDistance(Point a, Point b) {
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

inline Rect squareAround(Point centre, double half) {
    return {centre.x - half, centre.y - half, centre.x + half, centre.y + half};
}

inline Rect grown(const Rect& r, double by) { return {r.left - by, r.top - by, r.right + by, r.bottom + by}; }

// Obstacles are open sets: their border is allowed.
inline bool holdsInside(const Rect& r, Point p) { return p.x > r.left && p.x < r.right && p.y > r.top && p.y < r.bottom; }

inline bool holds(const Rect& r, Point p) { return p.x >= r.left && p.x <= r.right && p.y >= r.top && p.y <= r.bottom; }

inline bool overlaps(const Rect& a, const Rect& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

inline Point clampInto(const Rect& r, Point p) {
    return {std::clamp(p.x, r.left, r.right), std::clamp(p.y, r.top, r.bottom)};
}

// Does the closed segment a-b enter the open rectangle? Separating axes: x, y and the normal of the segment.
inline bool enters(const Rect& r, Point a, Point b) {
    if (std::max(a.x, b.x) <= r.left || std::min(a.x, b.x) >= r.right) return false;
    if (std::max(a.y, b.y) <= r.top || std::min(a.y, b.y) >= r.bottom) return false;
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    if (dx == 0 && dy == 0) return true;
    const double highest = dx * ((dx > 0 ? r.bottom : r.top) - a.y) - dy * ((dy > 0 ? r.left : r.right) - a.x);
    const double lowest = dx * ((dx > 0 ? r.top : r.bottom) - a.y) - dy * ((dy > 0 ? r.right : r.left) - a.x);
    return highest > 0 && lowest < 0;
}

}  // namespace muster
