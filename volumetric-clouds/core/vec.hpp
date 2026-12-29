// Three numbers: a place, a direction or a colour.
#pragma once

#include <algorithm>
#include <cmath>

namespace nimbus {

inline constexpr double pi = 3.14159265358979323846;

struct Vec3 {
    double x = 0;
    double y = 0;
    double z = 0;

    double& operator[](int axis) { return axis == 0 ? x : axis == 1 ? y : z; }
    double operator[](int axis) const { return axis == 0 ? x : axis == 1 ? y : z; }
    Vec3& operator+=(const Vec3& b) { return *this = {x + b.x, y + b.y, z + b.z}; }
    Vec3& operator*=(const Vec3& b) { return *this = {x * b.x, y * b.y, z * b.z}; }
    friend Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend Vec3 operator*(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
    friend Vec3 operator/(const Vec3& a, const Vec3& b) { return {a.x / b.x, a.y / b.y, a.z / b.z}; }
    friend Vec3 operator*(const Vec3& a, double f) { return {a.x * f, a.y * f, a.z * f}; }
    friend Vec3 operator*(double f, const Vec3& a) { return a * f; }
    friend bool operator==(const Vec3&, const Vec3&) = default;
};

inline Vec3 all(double v) { return {v, v, v}; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(const Vec3& a) { return a * (1 / length(a)); }
inline double mix(double a, double b, double t) { return a + (b - a) * t; }
inline Vec3 mix(const Vec3& a, const Vec3& b, double t) { return a + (b - a) * t; }
inline double unit(double v) { return std::clamp(v, 0.0, 1.0); }
// 0 below `from`, 1 above `to`, soft between them.
inline double ramp(double from, double to, double v) {
    const double t = unit((v - from) / (to - from));
    return t * t * (3 - 2 * t);
}
inline Vec3 exp(const Vec3& a) { return {std::exp(a.x), std::exp(a.y), std::exp(a.z)}; }
inline double fraction(double v) { return v - std::floor(v); }
inline double radians(double degrees) { return degrees * pi / 180; }

struct Ray {
    Vec3 from;
    Vec3 direction;  // of length 1
    Vec3 at(double t) const { return from + direction * t; }
};

}  // namespace nimbus
