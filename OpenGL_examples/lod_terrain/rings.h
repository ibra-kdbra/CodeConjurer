// Square rings of triangles around the camera. Each ring has cells twice as large as the one inside it.
// All coordinates are units of the terrain, which reaches from 0 to `extent`; the finest cells are 1 wide.
//
// Two neighbouring rings fit because of two rules:
//   1. A ring only moves in steps of two of its own cells. So its border always lies on the grid of the
//      next ring.
//   2. Towards its border every second corner of a ring slides onto its neighbour (settle). At the
//      border the ring has the corners of the next ring and no others.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

class Rings {
 public:
  static constexpr int kCells = 64;  // along the side of a ring; a multiple of 4
  // Distance from the camera in cells between which the corners slide. The inner border of a ring is
  // at most 17 cells away, the outer one at least 30.
  static constexpr float kSlideFrom = 18, kSlideTo = 29.5f;

  // The extent is a power of two and at least the width of the finest ring.
  explicit Rings(int extent) : extent_(extent) {
    // The last ring has to reach the far side of the terrain from every place on it.
    while (float(1 << (levels_ - 1)) * (kCells / 2 - 2) < float(extent)) ++levels_;
  }

  int levels() const { return levels_; }
  float extent() const { return float(extent_); }

  // Moves the rings to the camera. True if a ring has moved and the mesh is new.
  bool follow(glm::vec2 camera) {
    camera_ = glm::clamp(camera, glm::vec2(0), glm::vec2(float(extent_)));
    std::vector<glm::ivec2> corners;
    for (int level = 0; level < levels_; ++level) corners.push_back(cornerOf(level));
    if (corners == corners_) return false;
    corners_ = corners;
    build();
    return true;
  }

  // Centre of the rings: the camera, or the nearest place of the terrain.
  glm::vec2 centre() const { return camera_; }

  // x, z and size of the cells for every corner. Triangles face upwards.
  const std::vector<glm::vec3>& corners() const { return vertices_; }
  const std::vector<uint32_t>& indices() const { return indices_; }

  // Where a corner is drawn. The vertex shader has the same function.
  static glm::vec2 settle(const glm::vec3& corner, glm::vec2 centre, float extent) {
    const glm::vec2 place(corner.x, corner.y);
    const float cell = corner.z;
    const glm::vec2 away = glm::abs(place - centre) / cell;
    const float slide = std::clamp((std::max(away.x, away.y) - kSlideFrom) / (kSlideTo - kSlideFrom), 0.0f, 1.0f);
    const glm::vec2 odd = glm::mod(place / cell, 2.0f);  // 1 for every second corner
    return glm::clamp(place - odd * cell * slide, glm::vec2(0), glm::vec2(extent));
  }

 private:
  glm::ivec2 cornerOf(int level) const {
    const int cell = 1 << level;
    return glm::ivec2(glm::floor(camera_ / float(2 * cell))) * 2 * cell - kCells / 2 * cell;
  }

  void build() {
    vertices_.clear();
    indices_.clear();
    for (int level = 0; level < levels_; ++level) {
      const int cell = 1 << level;
      const glm::ivec2 start = corners_[size_t(level)];
      const uint32_t first = uint32_t(vertices_.size());
      for (int z = 0; z <= kCells; ++z)
        for (int x = 0; x <= kCells; ++x)
          vertices_.push_back(glm::vec3(float(start.x + x * cell), float(start.y + z * cell), float(cell)));
      // The place of the next smaller ring stays empty.
      glm::ivec2 hole(-kCells);
      if (level > 0) hole = (corners_[size_t(level - 1)] - start) / cell;
      for (int z = 0; z < kCells; ++z)
        for (int x = 0; x < kCells; ++x) {
          const bool inside = x >= hole.x && x < hole.x + kCells / 2 && z >= hole.y && z < hole.y + kCells / 2;
          if (inside) continue;
          // Outside of the terrain all corners of a cell end on its border. Such triangles would stand upright
          // in the plane of the wall. The border is a multiple of two cells of every ring, so no cell crosses it.
          const glm::ivec2 near = start + glm::ivec2(x, z) * cell;
          if (near.x + cell <= 0 || near.y + cell <= 0 || near.x >= extent_ || near.y >= extent_) continue;
          const uint32_t a = first + uint32_t(z * (kCells + 1) + x), b = a + 1, c = a + kCells + 1, d = c + 1;
          indices_.insert(indices_.end(), {a, d, b, a, c, d});
        }
    }
  }

  int extent_, levels_ = 1;
  glm::vec2 camera_{0};
  std::vector<glm::ivec2> corners_;  // of the rings, to notice when one has moved
  std::vector<glm::vec3> vertices_;
  std::vector<uint32_t> indices_;
};
