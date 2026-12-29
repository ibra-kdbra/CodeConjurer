#include "kit/shapes.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>

#include "kit/error.h"

namespace kit {
namespace {

constexpr double kTurn = 6.283185307179586;

// Room for a grid of corners. Computed with 64 bits, because the indices have only 32.
void reserve(MeshData& mesh, int64_t columns, int64_t rows) {
  const int64_t corners = (columns + 1) * (rows + 1);
  if (columns < 1 || rows < 1 || corners > int64_t(std::numeric_limits<uint32_t>::max()))
    throw Error("a mesh of " + std::to_string(columns) + " x " + std::to_string(rows) + " cells is not possible");
  mesh.vertices.reserve(size_t(corners));
  mesh.indices.reserve(size_t(columns * rows * 6));
}

}  // namespace

MeshData& MeshData::add(const MeshData& part, const glm::mat4& placement, const glm::vec3& colour) {
  if (vertices.size() + part.vertices.size() > std::numeric_limits<uint32_t>::max())
    throw Error("a mesh has too many vertices");
  const uint32_t first = uint32_t(vertices.size());
  // A normal is no direction between two points: it needs the inverse transpose.
  const glm::mat3 turn = glm::transpose(glm::inverse(glm::mat3(placement)));
  for (Vertex vertex : part.vertices) {
    vertex.position = glm::vec3(placement * glm::vec4(vertex.position, 1));
    vertex.normal = glm::normalize(turn * vertex.normal);
    vertex.colour = colour;
    vertices.push_back(vertex);
  }
  for (const uint32_t index : part.indices) indices.push_back(first + index);
  return *this;
}

MeshData& MeshData::add(const MeshData& part, const glm::vec3& place, const glm::vec3& colour) {
  return add(part, glm::translate(glm::mat4(1), place), colour);
}

MeshData box(const glm::vec3& size) {
  MeshData mesh;
  for (int axis = 0; axis < 3; ++axis)
    for (const float side : {1.0f, -1.0f}) {
      glm::vec3 normal(0), across(0);
      normal[axis] = side;
      across[(axis + 1) % 3] = 1;
      const glm::vec3 up = glm::cross(normal, across);
      const uint32_t first = uint32_t(mesh.vertices.size());
      for (const glm::vec2 corner : {glm::vec2(0, 0), glm::vec2(1, 0), glm::vec2(1, 1), glm::vec2(0, 1)}) {
        const glm::vec3 unit = normal + across * (corner.x * 2 - 1) + up * (corner.y * 2 - 1);
        mesh.vertices.push_back({unit * size * 0.5f, normal, corner, glm::vec3(1)});
      }
      for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) mesh.indices.push_back(first + i);
    }
  return mesh;
}

MeshData plane(float width, float depth, int columns, int rows) {
  MeshData mesh;
  reserve(mesh, columns, rows);
  for (int row = 0; row <= rows; ++row)
    for (int column = 0; column <= columns; ++column) {
      const glm::vec2 uv(float(column) / float(columns), float(row) / float(rows));
      mesh.vertices.push_back({{(uv.x - 0.5f) * width, 0, (0.5f - uv.y) * depth}, {0, 1, 0}, uv, glm::vec3(1)});
    }
  const uint32_t stride = uint32_t(columns) + 1;
  for (uint32_t row = 0; row < uint32_t(rows); ++row)
    for (uint32_t column = 0; column < uint32_t(columns); ++column) {
      const uint32_t a = row * stride + column, b = a + 1, c = b + stride, d = a + stride;
      mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d});
    }
  return mesh;
}

MeshData sphere(float radius, int segments, int rings) {
  if (segments < 3 || rings < 2) throw Error("a sphere needs 3 segments and 2 rings");
  MeshData mesh;
  reserve(mesh, segments, rings);
  for (int ring = 0; ring <= rings; ++ring)
    for (int segment = 0; segment <= segments; ++segment) {
      // The seam and the poles use exactly the same numbers on both sides, so the surface is closed.
      const double down = kTurn / 2 * ring / rings, around = kTurn * (segment % segments) / segments;
      const double wide = ring == 0 || ring == rings ? 0.0 : std::sin(down);
      const glm::vec3 normal(wide * std::sin(around), std::cos(down), wide * std::cos(around));
      mesh.vertices.push_back(
          {normal * radius, normal, {float(segment) / float(segments), 1 - float(ring) / float(rings)}, glm::vec3(1)});
    }
  const uint32_t stride = uint32_t(segments) + 1;
  for (uint32_t ring = 0; ring < uint32_t(rings); ++ring)
    for (uint32_t segment = 0; segment < uint32_t(segments); ++segment) {
      const uint32_t a = ring * stride + segment, b = a + stride;
      if (ring + 1 < uint32_t(rings)) mesh.indices.insert(mesh.indices.end(), {a, b, b + 1});
      if (ring > 0) mesh.indices.insert(mesh.indices.end(), {a, b + 1, a + 1});
    }
  return mesh;
}

MeshData cone(float lower, float upper, float height, int segments, bool lids) {
  if (segments < 3) throw Error("a cone needs 3 segments");
  MeshData mesh;
  reserve(mesh, segments, 5);
  auto rim = [&](int segment, float radius, float y) {
    const double around = kTurn * (segment % segments) / segments;
    return glm::vec3(radius * std::sin(around), y, radius * std::cos(around));
  };
  // The side leans by the difference of the radii.
  const glm::vec2 lean = glm::normalize(glm::vec2(height, lower - upper));
  for (int segment = 0; segment <= segments; ++segment) {
    const glm::vec3 out = rim(segment, 1, 0);
    const glm::vec3 normal(out.x * lean.x, lean.y, out.z * lean.x);
    const float u = float(segment) / float(segments);
    mesh.vertices.push_back({rim(segment, lower, 0), normal, {u, 0}, glm::vec3(1)});
    mesh.vertices.push_back({rim(segment, upper, height), normal, {u, 1}, glm::vec3(1)});
  }
  for (uint32_t i = 0; i < uint32_t(segments); ++i) {
    const uint32_t a = 2 * i;
    mesh.indices.insert(mesh.indices.end(), {a, a + 2, a + 3});
    if (upper > 0) mesh.indices.insert(mesh.indices.end(), {a, a + 3, a + 1});
  }
  auto lid = [&](float radius, float y, float facing) {
    if (radius <= 0) return;
    const uint32_t centre = uint32_t(mesh.vertices.size());
    mesh.vertices.push_back({{0, y, 0}, {0, facing, 0}, {0.5f, 0.5f}, glm::vec3(1)});
    for (int segment = 0; segment < segments; ++segment) {
      const glm::vec3 place = rim(segment, radius, y), out = rim(segment, 0.5f, 0);
      mesh.vertices.push_back({place, {0, facing, 0}, {0.5f + out.x, 0.5f + out.z}, glm::vec3(1)});
    }
    for (uint32_t i = 0; i < uint32_t(segments); ++i) {
      const uint32_t here = centre + 1 + i, next = centre + 1 + (i + 1) % uint32_t(segments);
      if (facing > 0) mesh.indices.insert(mesh.indices.end(), {centre, here, next});
      else mesh.indices.insert(mesh.indices.end(), {centre, next, here});
    }
  };
  if (lids) {
    lid(lower, 0, -1);
    lid(upper, height, 1);
  }
  return mesh;
}

MeshData faceted(const MeshData& mesh) {
  MeshData result;
  result.vertices.reserve(mesh.indices.size());
  for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
    Vertex corner[3];
    for (size_t j = 0; j < 3; ++j) corner[j] = mesh.vertices[mesh.indices[i + j]];
    const glm::vec3 normal = glm::normalize(
        glm::cross(corner[1].position - corner[0].position, corner[2].position - corner[0].position));
    for (Vertex& vertex : corner) {
      vertex.normal = normal;
      result.indices.push_back(uint32_t(result.vertices.size()));
      result.vertices.push_back(vertex);
    }
  }
  return result;
}

}  // namespace kit
