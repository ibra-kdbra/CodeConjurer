#include "kit/noise.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace kit {
namespace {

// The lattice repeats after 2^31 cells. Reducing the number while it is still floating point keeps
// the conversion to an integer defined for every coordinate.
constexpr double kPeriod = 2147483648.0;

int64_t cellOf(double whole) { return int64_t(std::abs(whole) < kPeriod ? whole : std::fmod(whole, kPeriod)); }

// 256 slopes of length 1, evenly around the circle.
const std::array<glm::dvec2, 256>& slopes() {
  static const std::array<glm::dvec2, 256> table = [] {
    std::array<glm::dvec2, 256> made;
    for (size_t i = 0; i < made.size(); ++i) {
      const double angle = double(i) * (6.283185307179586 / 256);
      made[i] = {std::cos(angle), std::sin(angle)};
    }
    return made;
  }();
  return table;
}

double fade(double t) { return t * t * t * (t * (t * 6 - 15) + 10); }

}  // namespace

uint64_t scramble(uint64_t bits) {
  bits += 0x9e3779b97f4a7c15ull;
  bits = (bits ^ (bits >> 30)) * 0xbf58476d1ce4e5b9ull;
  bits = (bits ^ (bits >> 27)) * 0x94d049bb133111ebull;
  return bits ^ (bits >> 31);
}

uint64_t Random::next() {
  const uint64_t result = scramble(state_);
  state_ += 0x9e3779b97f4a7c15ull;
  return result;
}

float Random::in(float least, float most) {
  const float unit = float(next() >> 40) * 0x1p-24f;  // 24 bits: 0 <= unit < 1
  const float value = least + (most - least) * unit;
  return value < most ? value : least;
}

int Random::below(int count) { return int(next() % uint64_t(std::max(count, 1))); }

glm::vec3 Random::direction() {
  const float y = in(-1, 1), angle = in(0, 6.2831853f), ring = std::sqrt(std::max(0.0f, 1 - y * y));
  return {ring * std::cos(angle), y, ring * std::sin(angle)};
}

float Noise::at(double x, double y) const {
  if (!std::isfinite(x) || !std::isfinite(y)) return 0;
  const double wholeX = std::floor(x), wholeY = std::floor(y);
  const double u = x - wholeX, v = y - wholeY;
  const int64_t cx = cellOf(wholeX), cy = cellOf(wholeY);
  // How high the slope of a corner has risen at this place.
  const auto& all = slopes();
  auto corner = [&](int dx, int dy) {
    const uint64_t column = uint64_t(cellOf(double(cx + dx))), row = uint64_t(cellOf(double(cy + dy)));
    const glm::dvec2& slope = all[scramble(scramble(seed_ ^ column) + row) >> 56];
    return slope.x * (u - dx) + slope.y * (v - dy);
  };
  const double a = fade(u), b = fade(v);
  const double low = glm::mix(corner(0, 0), corner(1, 0), a);
  const double high = glm::mix(corner(0, 1), corner(1, 1), a);
  // With unit slopes the sum stays within sqrt(1/2).
  return float(std::clamp((low + (high - low) * b) * 1.41421356, -1.0, 1.0));
}

float Noise::layers(double x, double y, int count) const {
  double sum = 0, weight = 1, total = 0;
  for (int i = 0; i < count; ++i) {
    // The shift keeps the zeros of the layers from lying on top of each other.
    sum += weight * at(x + i * 17.31, y - i * 9.73);
    total += weight;
    weight /= 2;
    x *= 2;
    y *= 2;
  }
  return total > 0 ? float(sum / total) : 0;
}

}  // namespace kit
