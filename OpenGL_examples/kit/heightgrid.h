// Ground given by heights on a grid. Its mesh, its normals and the height under a walking camera
// all come from the same numbers.
#pragma once
#include <functional>
#include <glm/glm.hpp>
#include <vector>

#include "kit/shapes.h"

namespace kit {

class HeightGrid {
 public:
  // `columns` x `rows` points, `spacing` units apart, around the origin.
  HeightGrid(int columns, int rows, float spacing, const std::function<float(float x, float z)>& height);

  int columns() const { return columns_; }
  int rows() const { return rows_; }
  float spacing() const { return spacing_; }
  glm::vec2 halfSize() const { return half_; }  // the grid reaches from -halfSize to +halfSize
  float least() const { return least_; }
  float most() const { return most_; }
  const std::vector<float>& heights() const { return heights_; }

  float point(int column, int row) const;      // indices outside are moved to the border
  glm::vec3 normal(int column, int row) const;
  float at(float x, float z) const;            // on the drawn triangles; places outside are moved to the border
  MeshData mesh() const;                       // each cell is cut from (0,0) to (1,1)
  MeshData wall(float above, float below) const;  // stands on the border and follows the ground

 private:
  int columns_, rows_;
  float spacing_;
  glm::vec2 half_;
  float least_ = 0, most_ = 0;
  std::vector<float> heights_;
};

}  // namespace kit
