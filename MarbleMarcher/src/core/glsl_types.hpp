// The small part of GLSL that the files in src/shared use, for the C++ compiler.
// Everything here is plain IEEE arithmetic (+ - * / sqrt), so results do not depend on a maths library.
#pragma once

#include <cmath>
#include <cstdint>

namespace marble {

using real = double;
using whole = std::uint32_t;

struct vec2 {
    real x = 0, y = 0;
    constexpr vec2() = default;
    constexpr vec2(real x_, real y_) : x(x_), y(y_) {}
};

struct vec3 {
    real x = 0, y = 0, z = 0;
    constexpr vec3() = default;
    constexpr explicit vec3(real all) : x(all), y(all), z(all) {}
    constexpr vec3(real x_, real y_, real z_) : x(x_), y(y_), z(z_) {}
    constexpr vec3& operator+=(const vec3& b) { x += b.x; y += b.y; z += b.z; return *this; }
    constexpr vec3& operator-=(const vec3& b) { x -= b.x; y -= b.y; z -= b.z; return *this; }
    constexpr vec3& operator*=(real k) { x *= k; y *= k; z *= k; return *this; }
};

struct vec4 {
    real x = 0, y = 0, z = 0, w = 0;
    constexpr vec4() = default;
    constexpr vec4(real x_, real y_, real z_, real w_) : x(x_), y(y_), z(z_), w(w_) {}
};

constexpr vec3 operator+(const vec3& a, const vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr vec3 operator-(const vec3& a, const vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr vec3 operator-(const vec3& a) { return {-a.x, -a.y, -a.z}; }
constexpr vec3 operator*(const vec3& a, const vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr vec3 operator*(const vec3& a, real k) { return {a.x * k, a.y * k, a.z * k}; }
constexpr vec3 operator*(real k, const vec3& a) { return a * k; }
constexpr vec3 operator/(const vec3& a, real k) { return {a.x / k, a.y / k, a.z / k}; }
constexpr vec4 operator*(const vec4& a, real k) { return {a.x * k, a.y * k, a.z * k, a.w * k}; }
constexpr bool operator==(const vec3& a, const vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

constexpr real min(real a, real b) { return b < a ? b : a; }
constexpr real max(real a, real b) { return a < b ? b : a; }
constexpr real abs(real a) { return a < 0 ? -a : a; }
constexpr real clamp(real v, real low, real high) { return min(max(v, low), high); }
constexpr real mix(real a, real b, real t) { return a * (1.0 - t) + b * t; }
constexpr real smoothstep(real low, real high, real v) {
    const real t = clamp((v - low) / (high - low), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

constexpr vec3 min(const vec3& a, real b) { return {min(a.x, b), min(a.y, b), min(a.z, b)}; }
constexpr vec3 max(const vec3& a, real b) { return {max(a.x, b), max(a.y, b), max(a.z, b)}; }
constexpr vec3 abs(const vec3& a) { return {abs(a.x), abs(a.y), abs(a.z)}; }
constexpr vec3 mix(const vec3& a, const vec3& b, real t) { return a * (1.0 - t) + b * t; }

constexpr real dot(const vec3& a, const vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr vec3 cross(const vec3& a, const vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
constexpr vec3 reflect(const vec3& v, const vec3& n) { return v - n * (2.0 * dot(n, v)); }

inline real sqrt(real a) { return std::sqrt(a); }
inline real exp(real a) { return std::exp(a); }
inline real pow(real a, real b) { return std::pow(a, b); }
inline real sin(real a) { return std::sin(a); }
inline real cos(real a) { return std::cos(a); }
inline real floor(real a) { return std::floor(a); }
inline real length(const vec3& a) { return std::sqrt(dot(a, a)); }
inline vec3 normalize(const vec3& a) { return a * (1.0 / length(a)); }

inline bool finite(const vec3& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

}  // namespace marble
