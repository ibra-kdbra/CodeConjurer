// Vectors, rotations, placements and simple bodies.
//
// The world has x to the right, y up and z away from the viewer (left-handed). Angles are in degrees, lengths in units.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace lanthorn {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kInfinity = std::numeric_limits<float>::infinity();

constexpr float radians(float degrees) { return degrees * (kPi / 180.0F); }
constexpr float degrees(float radians) { return radians * (180.0F / kPi); }
constexpr float clamp(float value, float low, float high) { return value < low ? low : value > high ? high : value; }
constexpr float mix(float a, float b, float share) { return a + (b - a) * share; }

struct Vec2 {
  float x = 0, y = 0;
  friend constexpr bool operator==(const Vec2& a, const Vec2& b) { return a.x == b.x && a.y == b.y; }
  friend constexpr bool operator!=(const Vec2& a, const Vec2& b) { return !(a == b); }
};

struct Vec3 {
  float x = 0, y = 0, z = 0;

  float& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
  float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
  constexpr Vec3& operator+=(const Vec3& b) { return *this = {x + b.x, y + b.y, z + b.z}; }
  constexpr Vec3& operator-=(const Vec3& b) { return *this = {x - b.x, y - b.y, z - b.z}; }
  constexpr Vec3& operator*=(float s) { return *this = {x * s, y * s, z * s}; }

  friend constexpr Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
  friend constexpr Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
  friend constexpr Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
  friend constexpr Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
  friend constexpr Vec3 operator*(float s, const Vec3& a) { return a * s; }
  // Channel by channel, for scales and colours.
  friend constexpr Vec3 operator*(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
  friend constexpr bool operator==(const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
  friend constexpr bool operator!=(const Vec3& a, const Vec3& b) { return !(a == b); }
};

struct Vec4 {
  float x = 0, y = 0, z = 0, w = 0;
  friend constexpr bool operator==(const Vec4& a, const Vec4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }
  friend constexpr bool operator!=(const Vec4& a, const Vec4& b) { return !(a == b); }
};

constexpr float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
// Without overflow or loss for every finite vector.
float length(const Vec3& v);
// The direction of v, or `otherwise` if v has none (zero or not finite).
Vec3 normalize(const Vec3& v, const Vec3& otherwise = {0, 0, 0});
constexpr Vec3 smaller(const Vec3& a, const Vec3& b) {
  return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z};
}
constexpr Vec3 larger(const Vec3& a, const Vec3& b) {
  return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z};
}
constexpr Vec3 mix(const Vec3& a, const Vec3& b, float share) { return a + (b - a) * share; }
inline bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
// Any unit vector at a right angle to the unit vector v.
Vec3 perpendicular(const Vec3& v);

// A rotation. Positive angles turn from z to x around y, from y to z around x and from x to y around z.
struct Quat {
  float w = 1, x = 0, y = 0, z = 0;

  static Quat around(const Vec3& axis, float degrees);
  // Yaw turns to the right, then pitch looks down, then roll tips the top to the left.
  static Quat angles(float yaw, float pitch, float roll = 0);
  // Looks along `forward`, with the top as near to `up` as possible. Also works straight up and down.
  static Quat look(const Vec3& forward, const Vec3& up = {0, 1, 0});

  friend constexpr bool operator==(const Quat& a, const Quat& b) { return a.w == b.w && a.x == b.x && a.y == b.y && a.z == b.z; }
  friend constexpr bool operator!=(const Quat& a, const Quat& b) { return !(a == b); }
};

Quat operator*(const Quat& a, const Quat& b);  // first b, then a
Vec3 operator*(const Quat& q, const Vec3& v);
constexpr Quat conjugate(const Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }
constexpr float dot(const Quat& a, const Quat& b) { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }
// Leaves a rotation alone that has length 1 already, so that repeated use changes nothing.
Quat normalize(const Quat& q);
inline bool finite(const Quat& q) { return std::isfinite(q.w) && std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z); }
// The shortest way from a to b, with constant speed.
Quat slerp(const Quat& a, const Quat& b, float share);
// Yaw, pitch and roll of a rotation. Straight up and down, where they are not unique, roll is 0.
Vec3 angles_of(const Quat& q);

// Position, rotation and scale; scale is applied first.
struct Placement {
  Vec3 position;
  Quat rotation;
  Vec3 scale{1, 1, 1};
  friend constexpr bool operator==(const Placement& a, const Placement& b) {
    return a.position == b.position && a.rotation == b.rotation && a.scale == b.scale;
  }
  friend constexpr bool operator!=(const Placement& a, const Placement& b) { return !(a == b); }
};
inline bool finite(const Placement& p) { return finite(p.position) && finite(p.rotation) && finite(p.scale); }

// Maps p to x*p.x + y*p.y + z*p.z + origin.
struct Affine {
  Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, origin;

  Affine() = default;
  Affine(const Vec3& x_axis, const Vec3& y_axis, const Vec3& z_axis, const Vec3& origin_point)
      : x(x_axis), y(y_axis), z(z_axis), origin(origin_point) {}
  explicit Affine(const Placement& placement);

  Vec3 point(const Vec3& p) const { return x * p.x + y * p.y + z * p.z + origin; }
  Vec3 vector(const Vec3& v) const { return x * v.x + y * v.y + z * v.z; }
  // The matrix that maps normals, without its scale: normalise the result. It is right for unequal and mirrored scales, and for
  // surfaces that a scale of 0 has made flat as long as two axes are left.
  Affine normals() const { return {cross(y, z), cross(z, x), cross(x, y), {}}; }
  float determinant() const { return dot(x, cross(y, z)); }
  // The largest factor by which a length can grow, or a little more.
  float largest_scale() const;
  friend bool operator==(const Affine& a, const Affine& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.origin == b.origin; }
  friend bool operator!=(const Affine& a, const Affine& b) { return !(a == b); }
};

Affine operator*(const Affine& a, const Affine& b);  // first b, then a
// Fails for a matrix without an inverse, for example with a scale of 0.
bool invert(const Affine& a, Affine* result);
inline bool finite(const Affine& a) { return finite(a.x) && finite(a.y) && finite(a.z) && finite(a.origin); }
// The placement that is nearest to the matrix. Exact unless the matrix has a shear, which no placement can express.
Placement decompose(const Affine& a);

// Columns, as OpenGL expects them.
struct Mat4 {
  std::array<Vec4, 4> column{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
  Mat4() = default;
  explicit Mat4(const Affine& a);
  Mat4(const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d) : column{{a, b, c, d}} {}
  const float* data() const { return &column[0].x; }
};
Mat4 operator*(const Mat4& a, const Mat4& b);
Vec4 operator*(const Mat4& m, const Vec4& v);
// Depth goes from -1 (near) to 1 (far), x and y from -1 to 1. `fov` is the vertical angle.
Mat4 perspective(float fov, float aspect, float near_distance, float far_distance);
Mat4 parallel(float width, float height, float near_distance, float far_distance);

struct Sphere {
  Vec3 centre;
  float radius = 0;
};

// All points between two corners. A new box is empty.
struct Box {
  Vec3 low{kInfinity, kInfinity, kInfinity}, high{-kInfinity, -kInfinity, -kInfinity};

  bool empty() const { return !(low.x <= high.x && low.y <= high.y && low.z <= high.z); }
  void add(const Vec3& p) {
    low = smaller(low, p);
    high = larger(high, p);
  }
  void add(const Box& b) {
    if (b.empty()) return;
    low = smaller(low, b.low);
    high = larger(high, b.high);
  }
  Vec3 centre() const { return low * 0.5F + high * 0.5F; }
  Vec3 half() const { return high * 0.5F - low * 0.5F; }
  bool contains(const Box& b) const {
    return b.empty() || (low.x <= b.low.x && low.y <= b.low.y && low.z <= b.low.z && high.x >= b.high.x && high.y >= b.high.y && high.z >= b.high.z);
  }
  friend bool operator==(const Box& a, const Box& b) { return a.low == b.low && a.high == b.high; }
};
inline bool overlap(const Box& a, const Box& b) {
  return a.low.x <= b.high.x && b.low.x <= a.high.x && a.low.y <= b.high.y && b.low.y <= a.high.y && a.low.z <= b.high.z && b.low.z <= a.high.z;
}
// The box around a transformed box; never smaller than the exact one because of rounding.
Box transform(const Affine& a, const Box& box);
// From a point to the nearest point of the box; 0 inside, infinite for an empty box.
float distance(const Vec3& p, const Box& box);
bool overlap(const Sphere& s, const Box& box);

// Points with dot(normal, p) + offset >= 0 are inside.
struct Plane {
  Vec3 normal;
  float offset = 0;
  float distance(const Vec3& p) const { return dot(normal, p) + offset; }
};

// The part of the world that a camera, a spot light or one side of a point light sees.
class ViewVolume {
 public:
  ViewVolume() = default;
  // From a matrix that maps the world to the unit cube of OpenGL.
  explicit ViewVolume(const Mat4& world_to_clip);

  // Never false if the body touches the volume; can be true for a body that is a little outside.
  bool may_see(const Box& box) const;
  bool may_see(const Sphere& sphere) const;
  bool contains(const Vec3& p) const;
  const std::array<Plane, 6>& planes() const { return planes_; }
  std::array<Plane, 6>& planes() { return planes_; }

 private:
  std::array<Plane, 6> planes_{};
};

struct Ray {
  Vec3 origin;
  Vec3 direction{0, 0, 1};  // of any length but 0
};

// Reproducible random numbers: the same seed gives the same numbers with every compiler.
class Random {
 public:
  explicit Random(std::uint64_t seed);
  std::uint32_t next();
  // From low to below high.
  float between(float low, float high);
  // From 0 to count - 1; count must not be 0.
  std::uint32_t below(std::uint32_t count);
  Vec3 direction();

 private:
  std::uint64_t state_;
};

}  // namespace lanthorn
