// Pictures made of formulas: sums of smooth noise that repeats at the edges, and joints between stones.
#include <algorithm>
#include <cmath>

#include "lanthorn/math.h"
#include "lanthorn/picture.h"

namespace lanthorn {
namespace {

// A number from 0 to 1 for a place of a lattice.
float lattice(std::uint32_t seed, int x, int y) {
  std::uint32_t h = seed * 0x9E3779B1U ^ static_cast<std::uint32_t>(x) * 0x85EBCA77U ^ static_cast<std::uint32_t>(y) * 0xC2B2AE3DU;
  h = (h ^ (h >> 15U)) * 0x2C1B3C6DU;
  h = (h ^ (h >> 12U)) * 0x297A2D39U;
  h ^= h >> 15U;
  return static_cast<float>(h >> 8U) * (1.0F / 16777215.0F);
}

float smooth(float t) { return t * t * (3.0F - 2.0F * t); }

// Noise with `cells` places along the whole picture; u and v go from 0 to 1.
float noise(std::uint32_t seed, float u, float v, int cells_x, int cells_y) {
  const float x = u * static_cast<float>(cells_x);
  const float y = v * static_cast<float>(cells_y);
  const float left = std::floor(x);
  const float top = std::floor(y);
  const float a = smooth(x - left);
  const float b = smooth(y - top);
  const auto at = [&](int dx, int dy) {
    return lattice(seed, (static_cast<int>(left) + dx) % cells_x, (static_cast<int>(top) + dy) % cells_y);
  };
  return mix(mix(at(0, 0), at(1, 0), a), mix(at(0, 1), at(1, 1), a), b);
}

// Several sizes of noise on top of each other, from 0 to 1.
float cloud(std::uint32_t seed, float u, float v, int cells, int layers) {
  float sum = 0;
  float weight = 0.5F;
  float total = 0;
  for (int i = 0; i < layers; ++i) {
    sum += weight * noise(seed + static_cast<std::uint32_t>(i), u, v, cells, cells);
    total += weight;
    weight *= 0.5F;
    cells *= 2;
  }
  return sum / total;
}

struct Point {
  Vec3 colour;
  float height;  // 0 to 1
};

// Rows of stones, every second one moved by half a stone. Returns 0 in a joint and 1 on a stone, and gives the number of the stone.
float stones(float u, float v, int columns, int rows, float joint, int* stone) {
  const float y = v * static_cast<float>(rows);
  const int row = static_cast<int>(y) % rows;
  const float x = u * static_cast<float>(columns) + (row % 2 == 1 ? 0.5F : 0.0F);
  const int column = static_cast<int>(x) % columns;
  *stone = row * columns + column;
  const float inside_x = x - std::floor(x);
  const float inside_y = y - std::floor(y);
  const float near_x = std::min(inside_x, 1.0F - inside_x) / static_cast<float>(columns);
  const float near_y = std::min(inside_y, 1.0F - inside_y) / static_cast<float>(rows);
  return smooth(clamp((std::min(near_x, near_y) - joint) / joint, 0, 1));
}

Point at(const Pattern& pattern, float u, float v) {
  const std::uint32_t seed = pattern.seed * 64U;
  const std::string& kind = pattern.kind;
  if (kind == "checker") {
    const bool dark = (static_cast<int>(u * 8) + static_cast<int>(v * 8)) % 2 == 1;
    return {dark ? Vec3{0.25F, 0.25F, 0.28F} : Vec3{0.9F, 0.9F, 0.9F}, 0.5F};
  }
  if (kind == "bricks" || kind == "slabs") {
    const bool bricks = kind == "bricks";
    int stone = 0;
    const float solid = bricks ? stones(u, v, 4, 8, 0.008F, &stone) : stones(u, v, 2, 2, 0.006F, &stone);
    const float tint = lattice(seed + 40, stone, 1);
    const float rough = cloud(seed, u, v, bricks ? 16 : 8, 4);
    const Vec3 joint{0.36F, 0.34F, 0.31F};
    const Vec3 colour = bricks ? mix(Vec3{0.55F, 0.27F, 0.2F}, Vec3{0.72F, 0.42F, 0.3F}, tint) : mix(Vec3{0.5F, 0.5F, 0.48F}, Vec3{0.66F, 0.63F, 0.57F}, tint);
    return {mix(joint, colour * (0.7F + 0.5F * rough), solid), 0.15F + solid * 0.6F + solid * rough * 0.25F};
  }
  if (kind == "plaster") {
    const float rough = cloud(seed, u, v, 6, 5);
    return {Vec3{0.8F, 0.76F, 0.66F} * (0.75F + 0.4F * rough), rough};
  }
  if (kind == "cloth") {
    const float threads = 32;
    const float x = u * threads - std::floor(u * threads);
    const float y = v * threads - std::floor(v * threads);
    const bool over = (static_cast<int>(u * threads) + static_cast<int>(v * threads)) % 2 == 0;
    const float along = over ? x : y;
    const float round = 4.0F * along * (1.0F - along);
    return {Vec3{0.85F, 0.85F, 0.85F} * (0.6F + 0.4F * round) * (0.85F + 0.3F * cloud(seed, u, v, 4, 3)), 0.3F + 0.6F * round};
  }
  if (kind == "bark") {
    const float ridges = noise(seed, u, v, 16, 3) * 0.65F + noise(seed + 9, u, v, 48, 12) * 0.35F;
    return {mix(Vec3{0.2F, 0.13F, 0.08F}, Vec3{0.5F, 0.37F, 0.25F}, ridges), ridges};
  }
  // Leaves.
  const float veins = std::fabs(noise(seed, u, v, 12, 12) - 0.5F) * 2.0F;
  const float tint = cloud(seed + 7, u, v, 4, 4);
  return {mix(Vec3{0.12F, 0.3F, 0.08F}, Vec3{0.4F, 0.62F, 0.2F}, tint) * (0.75F + 0.25F * veins), veins * 0.5F + tint * 0.5F};
}

std::uint8_t byte(float value) { return static_cast<std::uint8_t>(clamp(value, 0, 1) * 255.0F + 0.5F); }

template <typename Write>
Picture paint(const Pattern& pattern, const Write& write) {
  const std::vector<std::string>& kinds = pattern_kinds();
  if (std::find(kinds.begin(), kinds.end(), pattern.kind) == kinds.end()) throw Error("there is no pattern '" + pattern.kind + "'");
  if (pattern.size < 1 || pattern.size > 2048) throw Error("a pattern can have 1 to 2048 pixels per side, not " + std::to_string(pattern.size));
  Picture result(pattern.size, pattern.size, PixelFormat::rgba8);
  const float step = 1.0F / static_cast<float>(pattern.size);
  for (int y = 0; y < pattern.size; ++y) {
    for (int x = 0; x < pattern.size; ++x) {
      write(at(pattern, (static_cast<float>(x) + 0.5F) * step, (static_cast<float>(y) + 0.5F) * step), result.pixel(x, y));
    }
  }
  return result;
}

}  // namespace

const std::vector<std::string>& pattern_kinds() {
  static const std::vector<std::string> kinds{"bark", "bricks", "checker", "cloth", "leaves", "plaster", "slabs"};
  return kinds;
}

Picture make_pattern(const Pattern& pattern) {
  return paint(pattern, [](const Point& point, std::uint8_t* pixel) {
    pixel[0] = byte(point.colour.x);
    pixel[1] = byte(point.colour.y);
    pixel[2] = byte(point.colour.z);
    pixel[3] = 255;
  });
}

Picture make_pattern_normals(const Pattern& pattern) {
  const Picture heights = paint(pattern, [](const Point& point, std::uint8_t* pixel) {
    pixel[0] = pixel[1] = pixel[2] = byte(point.height);
    pixel[3] = 255;
  });
  // The slope between neighbours falls with the number of pixels, so the strength grows with it.
  return normals_of(heights, static_cast<float>(pattern.size) / 64.0F);
}

}  // namespace lanthorn
