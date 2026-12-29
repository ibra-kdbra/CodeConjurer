// Geometry in memory. All triangles run counter-clockwise seen from outside.
#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace kit {

struct Vertex {
  glm::vec3 position{0};
  glm::vec3 normal{0, 1, 0};
  glm::vec2 uv{0};
  glm::vec3 colour{1};
};

struct MeshData {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;

  // Appends a copy of `part`, moved by `placement` and painted in `colour`.
  MeshData& add(const MeshData& part, const glm::mat4& placement, const glm::vec3& colour);
  MeshData& add(const MeshData& part, const glm::vec3& place, const glm::vec3& colour);
};

MeshData box(const glm::vec3& size);  // centre at the origin
MeshData plane(float width, float depth, int columns = 1, int rows = 1);  // y = 0, facing up, uv from 0 to 1
MeshData sphere(float radius, int segments, int rings);
// Stands on y = 0; the upper radius may be 0. With lids it is closed at both ends.
MeshData cone(float lowerRadius, float upperRadius, float height, int segments, bool lids = true);

// Every triangle gets its own three vertices with the normal of the triangle.
MeshData faceted(const MeshData& mesh);

}  // namespace kit
