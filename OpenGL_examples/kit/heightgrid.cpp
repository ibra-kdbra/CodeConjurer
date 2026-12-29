#include "kit/heightgrid.h"

#include <algorithm>
#include <cmath>

#include "kit/error.h"

namespace kit {

HeightGrid::HeightGrid(int columns, int rows, float spacing, const std::function<float(float, float)>& height)
    : columns_(columns), rows_(rows), spacing_(spacing) {
  if (columns < 2 || rows < 2 || !(spacing > 0)) throw Error("a height grid needs 2 x 2 points");
  half_ = glm::vec2(float(columns - 1), float(rows - 1)) * spacing * 0.5f;
  heights_.reserve(size_t(columns) * size_t(rows));
  for (int row = 0; row < rows; ++row)
    for (int column = 0; column < columns; ++column)
      heights_.push_back(height(float(column) * spacing - half_.x, float(row) * spacing - half_.y));
  const auto [low, high] = std::minmax_element(heights_.begin(), heights_.end());
  least_ = *low;
  most_ = *high;
}

float HeightGrid::point(int column, int row) const {
  column = std::clamp(column, 0, columns_ - 1);
  row = std::clamp(row, 0, rows_ - 1);
  return heights_[size_t(row) * size_t(columns_) + size_t(column)];
}

glm::vec3 HeightGrid::normal(int column, int row) const {
  // Differences between the neighbours; at the border one of them is the point itself.
  const int left = std::max(column - 1, 0), right = std::min(column + 1, columns_ - 1);
  const int back = std::max(row - 1, 0), front = std::min(row + 1, rows_ - 1);
  const float slopeX = (point(right, row) - point(left, row)) / (float(right - left) * spacing_);
  const float slopeZ = (point(column, front) - point(column, back)) / (float(front - back) * spacing_);
  return glm::normalize(glm::vec3(-slopeX, 1, -slopeZ));
}

float HeightGrid::at(float x, float z) const {
  // Written so that a coordinate that is no number ends at the border as well.
  auto place = [](float value, float most) { return value > 0 ? std::min(value, most) : 0.0f; };
  const float gx = place((x + half_.x) / spacing_, float(columns_ - 1));
  const float gz = place((z + half_.y) / spacing_, float(rows_ - 1));
  const int column = std::min(int(gx), columns_ - 2), row = std::min(int(gz), rows_ - 2);
  const float u = gx - float(column), v = gz - float(row);
  const float h00 = point(column, row), h11 = point(column + 1, row + 1);
  if (u >= v) {
    const float h10 = point(column + 1, row);
    return h00 + u * (h10 - h00) + v * (h11 - h10);
  }
  const float h01 = point(column, row + 1);
  return h00 + v * (h01 - h00) + u * (h11 - h01);
}

MeshData HeightGrid::mesh() const {
  MeshData mesh;
  mesh.vertices.reserve(heights_.size());
  mesh.indices.reserve(size_t(columns_ - 1) * size_t(rows_ - 1) * 6);
  for (int row = 0; row < rows_; ++row)
    for (int column = 0; column < columns_; ++column)
      mesh.vertices.push_back({{float(column) * spacing_ - half_.x, point(column, row), float(row) * spacing_ - half_.y},
                               normal(column, row),
                               {float(column) / float(columns_ - 1), float(row) / float(rows_ - 1)},
                               glm::vec3(1)});
  const uint32_t stride = uint32_t(columns_);
  for (uint32_t row = 0; row + 1 < uint32_t(rows_); ++row)
    for (uint32_t column = 0; column + 1 < stride; ++column) {
      const uint32_t a = row * stride + column, b = a + 1, c = a + stride, d = c + 1;
      mesh.indices.insert(mesh.indices.end(), {a, d, b, a, c, d});
    }
  return mesh;
}

MeshData HeightGrid::wall(float above, float below) const {
  MeshData mesh;
  auto side = [&](int count, auto cornerAt, glm::vec3 inwards) {
    const uint32_t first = uint32_t(mesh.vertices.size());
    for (int i = 0; i < count; ++i) {
      const glm::ivec2 corner = cornerAt(i);
      const glm::vec3 ground(float(corner.x) * spacing_ - half_.x, point(corner.x, corner.y),
                             float(corner.y) * spacing_ - half_.y);
      mesh.vertices.push_back({ground - glm::vec3(0, below, 0), inwards, {float(i), 0}, glm::vec3(1)});
      mesh.vertices.push_back({ground + glm::vec3(0, above, 0), inwards, {float(i), 1}, glm::vec3(1)});
    }
    for (uint32_t i = 0; i + 1 < uint32_t(count); ++i) {
      const uint32_t a = first + 2 * i;
      mesh.indices.insert(mesh.indices.end(), {a, a + 2, a + 3, a, a + 3, a + 1});
    }
  };
  const int right = columns_ - 1, front = rows_ - 1;
  side(columns_, [&](int i) { return glm::ivec2(i, 0); }, {0, 0, 1});
  side(rows_, [&](int i) { return glm::ivec2(right, i); }, {-1, 0, 0});
  side(columns_, [&](int i) { return glm::ivec2(right - i, front); }, {0, 0, -1});
  side(rows_, [&](int i) { return glm::ivec2(0, front - i); }, {1, 0, 0});
  return mesh;
}

}  // namespace kit
