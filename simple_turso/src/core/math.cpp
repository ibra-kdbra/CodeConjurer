#include "lanthorn/math.h"

#include <limits>
#include <cstring>
#include <cstdint>
#include <algorithm>

namespace lanthorn {

float length(const Vec3& v) {
  const double x = v.x;
  const double y = v.y;
  const double z = v.z;
  return static_cast<float>(std::sqrt(x * x + y * y + z * z));
}

Vec3 normalize(const Vec3& v, const Vec3& otherwise) {
  const double x = v.x;
  const double y = v.y;
  const double z = v.z;
  const double size = std::sqrt(x * x + y * y + z * z);
  if (!(size > 0) || !std::isfinite(size)) return otherwise;
  return {static_cast<float>(x / size), static_cast<float>(y / size), static_cast<float>(z / size)};
}

Vec3 perpendicular(const Vec3& v) {
  // The axis that differs most from v gives the most exact result.
  const Vec3 other = std::fabs(v.x) < 0.6F ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
  return normalize(cross(v, other), {1, 0, 0});
}

Quat Quat::around(const Vec3& axis, float degrees) {
  const Vec3 unit = normalize(axis);
  // Whole turns are taken off first, because the sine of a large angle is not exact.
  const float half = radians(std::remainder(degrees, 720.0F)) * 0.5F;
  const float s = std::sin(half);
  return {std::cos(half), unit.x * s, unit.y * s, unit.z * s};
}

Quat Quat::angles(float yaw, float pitch, float roll) {
  return normalize(around({0, 1, 0}, yaw) * around({1, 0, 0}, pitch) * around({0, 0, 1}, roll));
}

namespace {

// From three axes at right angles to each other that form a right-handed system in the sense of cross(x, y) = z.
Quat from_axes(const Vec3& x, const Vec3& y, const Vec3& z) {
  const float trace = x.x + y.y + z.z;
  Quat q;
  if (trace > 0) {
    const float s = std::sqrt(trace + 1.0F) * 2.0F;
    q = {s * 0.25F, (y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s};
  } else if (x.x > y.y && x.x > z.z) {
    const float s = std::sqrt(std::max(0.0F, 1.0F + x.x - y.y - z.z)) * 2.0F;
    q = {(y.z - z.y) / s, s * 0.25F, (y.x + x.y) / s, (z.x + x.z) / s};
  } else if (y.y > z.z) {
    const float s = std::sqrt(std::max(0.0F, 1.0F + y.y - x.x - z.z)) * 2.0F;
    q = {(z.x - x.z) / s, (y.x + x.y) / s, s * 0.25F, (z.y + y.z) / s};
  } else {
    const float s = std::sqrt(std::max(0.0F, 1.0F + z.z - x.x - y.y)) * 2.0F;
    q = {(x.y - y.x) / s, (z.x + x.z) / s, (z.y + y.z) / s, s * 0.25F};
  }
  return normalize(q);
}

}  // namespace

Quat Quat::look(const Vec3& forward, const Vec3& up) {
  const Vec3 z = normalize(forward, {0, 0, 1});
  Vec3 x = cross(up, z);
  // Nearly parallel: any direction to the side will do.
  if (!(length(x) > 1e-5F * length(up))) x = cross(std::fabs(z.y) > 0.9F ? Vec3{0, 0, z.y > 0 ? -1.0F : 1.0F} : Vec3{0, 1, 0}, z);
  x = normalize(x, {1, 0, 0});
  return from_axes(x, cross(z, x), z);
}

Quat operator*(const Quat& a, const Quat& b) {
  return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
          a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}

Vec3 operator*(const Quat& q, const Vec3& v) {
  const Vec3 axis{q.x, q.y, q.z};
  const Vec3 side = cross(axis, v) * 2.0F;
  return v + side * q.w + cross(axis, side);
}

Quat normalize(const Quat& q) {
  const double size = std::sqrt(double{q.w} * q.w + double{q.x} * q.x + double{q.y} * q.y + double{q.z} * q.z);
  if (!(size > 0) || !std::isfinite(size)) return {};
  if (std::fabs(size - 1.0) < 1e-6) return q;
  return {static_cast<float>(q.w / size), static_cast<float>(q.x / size), static_cast<float>(q.y / size), static_cast<float>(q.z / size)};
}

Quat slerp(const Quat& a, const Quat& b, float share) {
  float cosine = dot(a, b);
  const float sign = cosine < 0 ? -1.0F : 1.0F;  // q and -q are the same rotation; one of them is nearer
  cosine = std::fabs(cosine);
  float from = 1.0F - share;
  float to = share;
  if (cosine < 0.9995F) {
    const float angle = std::acos(std::min(1.0F, cosine));
    const float s = std::sin(angle);
    from = std::sin(from * angle) / s;
    to = std::sin(to * angle) / s;
  }
  to *= sign;
  return normalize(Quat{a.w * from + b.w * to, a.x * from + b.x * to, a.y * from + b.y * to, a.z * from + b.z * to});
}

Vec3 angles_of(const Quat& q) {
  const Vec3 forward = q * Vec3{0, 0, 1};
  const Vec3 right = q * Vec3{1, 0, 0};
  const Vec3 up = q * Vec3{0, 1, 0};
  const float flat = std::hypot(forward.x, forward.z);
  const float pitch = degrees(std::atan2(-forward.y, flat));
  if (flat < 1e-4F) return {degrees(std::atan2(-right.z, right.x)), pitch, 0};
  return {degrees(std::atan2(forward.x, forward.z)), pitch, degrees(std::atan2(right.y, up.y))};
}

Affine::Affine(const Placement& placement) {
  const Quat& q = placement.rotation;
  x = Vec3{1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y)} * placement.scale.x;
  y = Vec3{2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x)} * placement.scale.y;
  z = Vec3{2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)} * placement.scale.z;
  origin = placement.position;
}

float Affine::largest_scale() const {
  // The norm of Frobenius is never below the largest factor; the root of the largest row and column sums is often nearer.
  const double xx = double{dot(x, x)};
  const double yy = double{dot(y, y)};
  const double zz = double{dot(z, z)};
  const double xy = std::fabs(double{dot(x, y)});
  const double xz = std::fabs(double{dot(x, z)});
  const double yz = std::fabs(double{dot(y, z)});
  return static_cast<float>(std::sqrt(std::max({xx + xy + xz, xy + yy + yz, xz + yz + zz})) * (1 + 1e-6));
}

Affine operator*(const Affine& a, const Affine& b) { return {a.vector(b.x), a.vector(b.y), a.vector(b.z), a.point(b.origin)}; }

bool invert(const Affine& a, Affine* result) {
  // In double precision, so that very small and very large scales have an inverse too.
  struct D3 {
    double x, y, z;
  };
  const auto wide = [](const Vec3& v) { return D3{v.x, v.y, v.z}; };
  const auto cross3 = [](const D3& u, const D3& v) { return D3{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x}; };
  const auto dot3 = [](const D3& u, const D3& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
  const D3 x = wide(a.x);
  const D3 y = wide(a.y);
  const D3 z = wide(a.z);
  const D3 rows[3] = {cross3(y, z), cross3(z, x), cross3(x, y)};
  const double determinant = dot3(x, rows[0]);
  const double sizes = std::sqrt(dot3(x, x) * dot3(y, y) * dot3(z, z));
  if (!std::isfinite(determinant) || !(std::fabs(determinant) > 1e-12 * sizes)) return false;
  const D3 origin = wide(a.origin);
  const auto part = [&](double value) { return static_cast<float>(value / determinant); };
  const Affine inverse({part(rows[0].x), part(rows[1].x), part(rows[2].x)}, {part(rows[0].y), part(rows[1].y), part(rows[2].y)},
                       {part(rows[0].z), part(rows[1].z), part(rows[2].z)},
                       {part(-dot3(rows[0], origin)), part(-dot3(rows[1], origin)), part(-dot3(rows[2], origin))});
  if (!finite(inverse)) return false;
  *result = inverse;
  return true;
}

Placement decompose(const Affine& a) {
  Placement result;
  result.position = a.origin;
  result.scale = {length(a.x), length(a.y), length(a.z)};
  // Axes that a scale of 0 has removed are filled in from the others.
  Vec3 x = normalize(a.x);
  Vec3 y = normalize(a.y);
  Vec3 z = normalize(a.z);
  const bool has_x = x != Vec3{};
  const bool has_y = y != Vec3{};
  const bool has_z = z != Vec3{};
  if (has_x && has_y && has_z) {
    if (dot(cross(x, y), z) < 0) {  // mirrored: which axis is taken is a matter of choice
      result.scale.x = -result.scale.x;
      x = -x;
    }
  } else if (!has_x && has_y && has_z) {
    x = normalize(cross(y, z), perpendicular(y));
  } else if (has_x && !has_y && has_z) {
    y = normalize(cross(z, x), perpendicular(z));
  } else if (has_x && has_y) {
    z = normalize(cross(x, y), perpendicular(x));
  } else if (has_x) {
    y = perpendicular(x);
  } else if (has_y) {
    x = perpendicular(y);
  } else if (has_z) {
    x = perpendicular(z);
    y = cross(z, x);
  } else {
    x = {1, 0, 0};
    y = {0, 1, 0};
  }
  // Right angles again, starting with x, in case of a shear.
  y = normalize(y - x * dot(x, y), perpendicular(x));
  result.rotation = from_axes(x, y, cross(x, y));
  return result;
}

Mat4::Mat4(const Affine& a)
    : column{{{a.x.x, a.x.y, a.x.z, 0}, {a.y.x, a.y.y, a.y.z, 0}, {a.z.x, a.z.y, a.z.z, 0}, {a.origin.x, a.origin.y, a.origin.z, 1}}} {}

Vec4 operator*(const Mat4& m, const Vec4& v) {
  const auto& c = m.column;
  return {c[0].x * v.x + c[1].x * v.y + c[2].x * v.z + c[3].x * v.w, c[0].y * v.x + c[1].y * v.y + c[2].y * v.z + c[3].y * v.w,
          c[0].z * v.x + c[1].z * v.y + c[2].z * v.z + c[3].z * v.w, c[0].w * v.x + c[1].w * v.y + c[2].w * v.z + c[3].w * v.w};
}

Mat4 operator*(const Mat4& a, const Mat4& b) { return {a * b.column[0], a * b.column[1], a * b.column[2], a * b.column[3]}; }

Mat4 perspective(float fov, float aspect, float near_distance, float far_distance) {
  const float height = 1.0F / std::tan(radians(fov) * 0.5F);
  const float range = far_distance - near_distance;
  return {{height / aspect, 0, 0, 0},
          {0, height, 0, 0},
          {0, 0, (far_distance + near_distance) / range, 1},
          {0, 0, -2.0F * far_distance * near_distance / range, 0}};
}

Mat4 parallel(float width, float height, float near_distance, float far_distance) {
  const float range = far_distance - near_distance;
  return {{2.0F / width, 0, 0, 0}, {0, 2.0F / height, 0, 0}, {0, 0, 2.0F / range, 0}, {0, 0, -(far_distance + near_distance) / range, 1}};
}

namespace {
// std::nextafter towards infinity, without the call into the library: boxes of very many objects are made each frame.
float next_up(float value) {
  if (!(value < kInfinity)) return value;
  if (value == 0) return std::numeric_limits<float>::denorm_min();
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  bits += value > 0 ? 1U : ~0U;
  std::memcpy(&value, &bits, sizeof bits);
  return value;
}
}  // namespace

Box transform(const Affine& a, const Box& box) {
  if (box.empty()) return {};
  Box result;
  for (int i = 0; i < 3; ++i) {
    double low = a.origin[i];
    double high = a.origin[i];
    const double axes[3] = {a.x[i], a.y[i], a.z[i]};
    for (int k = 0; k < 3; ++k) {
      const double first = axes[k] * box.low[k];
      const double second = axes[k] * box.high[k];
      low += std::min(first, second);
      high += std::max(first, second);
    }
    // One step outwards, because the points themselves are transformed in single precision.
    const double margin = 4e-7 * (std::fabs(low) + std::fabs(high) + std::fabs(double{a.origin[i]}));
    result.low[i] = -next_up(-static_cast<float>(low - margin));
    result.high[i] = next_up(static_cast<float>(high + margin));
  }
  return result;
}

float distance(const Vec3& p, const Box& box) {
  if (box.empty()) return kInfinity;
  return length({std::max({box.low.x - p.x, 0.0F, p.x - box.high.x}), std::max({box.low.y - p.y, 0.0F, p.y - box.high.y}),
                 std::max({box.low.z - p.z, 0.0F, p.z - box.high.z})});
}

bool overlap(const Sphere& s, const Box& box) { return distance(s.centre, box) <= s.radius; }

ViewVolume::ViewVolume(const Mat4& m) {
  // A point is inside if -w <= x, y, z <= w after the transformation; each of the six conditions is a plane.
  const auto row = [&](int i) {
    const auto pick = [i](const Vec4& v) { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; };
    return Vec4{pick(m.column[0]), pick(m.column[1]), pick(m.column[2]), pick(m.column[3])};
  };
  const Vec4 w = row(3);
  for (int i = 0; i < 3; ++i) {
    const Vec4 r = row(i);
    for (int side = 0; side < 2; ++side) {
      const float sign = side == 0 ? 1.0F : -1.0F;
      Plane plane{{w.x + sign * r.x, w.y + sign * r.y, w.z + sign * r.z}, w.w + sign * r.w};
      const float size = length(plane.normal);
      if (size > 0) {
        plane.normal *= 1.0F / size;
        plane.offset /= size;
      }
      planes_[static_cast<std::size_t>(i * 2 + side)] = plane;
    }
  }
}

namespace {

// How far rounding can move the distance of a point from a plane.
double rounding(const Plane& plane, const Vec3& p) {
  return 1e-6 * (std::fabs(double{plane.normal.x} * p.x) + std::fabs(double{plane.normal.y} * p.y) + std::fabs(double{plane.normal.z} * p.z) +
                 std::fabs(double{plane.offset}));
}
double exact_distance(const Plane& plane, const Vec3& p) {
  return double{plane.normal.x} * p.x + double{plane.normal.y} * p.y + double{plane.normal.z} * p.z + plane.offset;
}

}  // namespace

bool ViewVolume::may_see(const Box& box) const {
  if (box.empty()) return false;
  for (const Plane& plane : planes_) {
    // If the corner that lies farthest inside is outside, the whole box is.
    const Vec3 corner{plane.normal.x >= 0 ? box.high.x : box.low.x, plane.normal.y >= 0 ? box.high.y : box.low.y,
                      plane.normal.z >= 0 ? box.high.z : box.low.z};
    if (exact_distance(plane, corner) < -rounding(plane, corner)) return false;
  }
  return true;
}

bool ViewVolume::may_see(const Sphere& sphere) const {
  return std::all_of(planes_.begin(), planes_.end(), [&](const Plane& plane) {
    return exact_distance(plane, sphere.centre) >= -double{sphere.radius} - rounding(plane, sphere.centre);
  });
}

bool ViewVolume::contains(const Vec3& p) const {
  return std::all_of(planes_.begin(), planes_.end(), [&](const Plane& plane) { return plane.distance(p) >= 0; });
}

Random::Random(std::uint64_t seed) : state_(seed) {}

// SplitMix64 (Steele, Lea and Flood 2014): a counter with a mixing function, so every seed is good.
std::uint32_t Random::next() {
  state_ += 0x9E3779B97F4A7C15ULL;
  std::uint64_t z = state_;
  z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
  return static_cast<std::uint32_t>((z ^ (z >> 31U)) >> 32U);
}

float Random::between(float low, float high) {
  const float share = static_cast<float>(next() >> 8U) * (1.0F / 16777216.0F);
  return low + (high - low) * share;
}

std::uint32_t Random::below(std::uint32_t count) {
  return static_cast<std::uint32_t>((std::uint64_t{next()} * count) >> 32U);
}

Vec3 Random::direction() {
  // Points in a ball, thrown again until one is well inside; the limit only matters in theory.
  for (int i = 0; i < 100; ++i) {
    const Vec3 v{between(-1, 1), between(-1, 1), between(-1, 1)};
    const float size = length(v);
    if (size > 0.1F && size <= 1.0F) return v * (1.0F / size);
  }
  return {0, 1, 0};
}

}  // namespace lanthorn
