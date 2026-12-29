// The landscape once more, for four points at the same time. The compiler turns the lanes into SSE2 or NEON registers;
// every lane gets exactly the operations a single point would get, so the results are the same to the last bit.
#pragma once

#include <cmath>

#include "core/scene.hpp"

namespace marble::lanes {

inline constexpr int laneCount = 4;

struct real {
    using Pair = double __attribute__((vector_size(16)));
    Pair a, b;

    real() : a{0, 0}, b{0, 0} {}
    real(double all) : a{all, all}, b{all, all} {}  // numbers in the text stand for four equal lanes
    real(Pair a_, Pair b_) : a(a_), b(b_) {}
};

inline real operator+(const real& x, const real& y) { return {x.a + y.a, x.b + y.b}; }
inline real operator-(const real& x, const real& y) { return {x.a - y.a, x.b - y.b}; }
inline real operator*(const real& x, const real& y) { return {x.a * y.a, x.b * y.b}; }
inline real operator/(const real& x, const real& y) { return {x.a / y.a, x.b / y.b}; }
inline real min(const real& x, const real& y) { return {y.a < x.a ? y.a : x.a, y.b < x.b ? y.b : x.b}; }
inline real max(const real& x, const real& y) { return {x.a < y.a ? y.a : x.a, x.b < y.b ? y.b : x.b}; }
inline real abs(const real& x) { return {x.a < 0.0 ? -x.a : x.a, x.b < 0.0 ? -x.b : x.b}; }
inline real sqrt(const real& x) {
    return {real::Pair{std::sqrt(x.a[0]), std::sqrt(x.a[1])}, real::Pair{std::sqrt(x.b[0]), std::sqrt(x.b[1])}};
}

struct vec3 {
    real x, y, z;
    vec3() = default;
    vec3(const real& x_, const real& y_, const real& z_) : x(x_), y(y_), z(z_) {}
    vec3(const marble::vec3& all) : x(all.x), y(all.y), z(all.z) {}
};

struct vec4 {
    real x, y, z, w;
    vec4() = default;
    vec4(const marble::vec4& all) : x(all.x), y(all.y), z(all.z), w(all.w) {}
};

inline vec3 operator+(const vec3& a, const vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline vec3 operator-(const vec3& a, const vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline vec3 operator*(const vec3& a, const real& k) { return {a.x * k, a.y * k, a.z * k}; }
inline vec3 max(const vec3& a, const real& b) { return {max(a.x, b), max(a.y, b), max(a.z, b)}; }
inline vec3 abs(const vec3& a) { return {abs(a.x), abs(a.y), abs(a.z)}; }
inline real dot(const vec3& a, const vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline real length(const vec3& a) { return sqrt(dot(a, a)); }

#define READS const
#define INPUT(type, name) type name{};
#define INPUT_ARRAY(type, name, count) type name[count]{};
struct Landscape {
#include "shared/landscape_inputs.glsl"
#include "shared/landscape.glsl"

    Landscape() = default;
    explicit Landscape(const marble::Landscape& from) {
#undef INPUT
#undef INPUT_ARRAY
#define INPUT(type, name) name = from.name;
#define INPUT_ARRAY(type, name, count) for (int i = 0; i < count; ++i) name[i] = from.name[i];
#include "shared/landscape_inputs.glsl"
    }
};
#undef INPUT_ARRAY
#undef INPUT
#undef READS

}  // namespace marble::lanes
