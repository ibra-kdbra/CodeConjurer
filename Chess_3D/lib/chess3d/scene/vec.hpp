// Points and directions in space.
#pragma once

#include <cmath>

namespace scene {

constexpr double pi = 3.14159265358979323846;

struct Vec3 {
    double x = 0;
    double y = 0;
    double z = 0;

    friend constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend constexpr Vec3 operator*(Vec3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
    friend constexpr Vec3 operator*(double k, Vec3 a) { return a * k; }
};

constexpr double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
/// The direction of a vector; the zero vector stays zero.
inline Vec3 normalized(Vec3 a) {
    const double n = length(a);
    return n > 0 ? a * (1 / n) : a;
}

struct Ray {
    Vec3 origin;
    Vec3 direction;  // of length 1
};

/// A rectangle in the window, in pixels from the upper left corner.
struct Rect {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;

    constexpr bool contains(double px, double py) const { return px >= x && py >= y && px < x + width && py < y + height; }
    constexpr double right() const { return x + width; }
    constexpr double bottom() const { return y + height; }
};

/// True if the two rectangles have more than an edge in common.
constexpr bool overlap(const Rect& a, const Rect& b) {
    constexpr double slack = 1e-6;
    return a.x + slack < b.right() && b.x + slack < a.right() && a.y + slack < b.bottom() && b.y + slack < a.bottom();
}

}  // namespace scene
