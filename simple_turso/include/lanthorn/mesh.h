// Bodies made of triangles.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "lanthorn/error.h"
#include "lanthorn/math.h"

namespace lanthorn {

constexpr int kMostBones = 256;  // per mesh

struct Vertex {
  Vec3 position;
  Vec3 normal;
  Vec2 uv;       // (0, 0) is the top left corner of a picture
  Vec4 tangent;  // the direction of growing u; w is 1 or -1, so that cross(normal, tangent) * w points to the top of the picture
  std::array<std::uint16_t, 4> bones{};
  std::array<std::uint16_t, 4> weights{};  // parts of 65535 that add up to it; all 0 in a mesh without bones
};

struct Bone {
  std::string name;
  int parent = -1;  // comes before its children; -1 for a root
  Placement rest;   // relative to the parent
  Affine to_bone;   // from the space of the mesh to the space of the bone, in the pose in which the skin was made
};

// Triangles that share a material.
struct Part {
  std::uint32_t first = 0;  // place in Mesh::indices
  std::uint32_t count = 0;
  std::uint32_t material = 0;  // place in Mesh::materials
};

// What is drawn from a certain distance on.
struct Detail {
  float distance = 0;
  std::vector<Part> parts;
};

// The hit of a ray with a triangle.
struct TriangleHit {
  float distance;  // in lengths of the direction
  std::uint32_t triangle;  // place of its first index in Mesh::indices
};

class Mesh {
 public:
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> indices;
  std::vector<Detail> details;         // the finest first, with growing distances
  std::vector<std::string> materials;  // names, for the assignment of materials
  std::vector<Bone> bones;

  // Checks that everything fits together, computes what is missing and prepares the search for hits. Must be called once after the
  // mesh was filled. Throws Error, for example "index 7 of 6 vertices".
  void finish();

  const Box& box() const { return box_; }  // of all details
  bool has_bones() const { return !bones.empty(); }
  std::size_t triangles(std::size_t detail) const;
  int bone(std::string_view name) const;  // -1 if there is none
  // For every bone, the box of the vertices that it moves, in the space of the bone.
  const std::vector<Box>& bone_boxes() const { return bone_boxes_; }

  // The nearest hit with the finest detail between 0 and `longest`. Both sides of a triangle count.
  bool hit(const Ray& ray, float longest, TriangleHit* result) const;
  std::size_t memory() const;  // in bytes

 private:
  struct Node {
    Box box;
    std::uint32_t first;  // place in order_ for a leaf, else the second child; the first child follows its parent
    std::uint32_t count;  // 0 for inner nodes
  };
  void check() const;
  void add_normals();
  void add_tangents();
  void build_index();

  Box box_;
  std::vector<Box> bone_boxes_;
  std::vector<Node> nodes_;
  std::vector<std::uint32_t> order_;  // triangles, by the place of their first index
};

// The hit of a ray with one triangle, in double precision so that the smallest triangles are found.
bool hit_triangle(const Ray& ray, const Vec3& a, const Vec3& b, const Vec3& c, float longest, float* distance);
// Whether the ray meets the box between 0 and `longest`; never false because of rounding.
bool may_hit(const Ray& ray, const Box& box, float longest);

// Bodies made of formulas, all around the origin.
struct Shape {
  std::string kind = "box";  // one of shape_kinds()
  Vec3 size{1, 1, 1};        // of the whole body along each axis
  int detail = 0;            // 0 takes a number that fits the shape; else segments around, 3 to 256
  float repeat = 1;          // how often a picture repeats per unit; 0 stretches it once over each side
  std::uint32_t seed = 1;    // for plants
  friend bool operator==(const Shape& a, const Shape& b) {
    return a.kind == b.kind && a.size == b.size && a.detail == b.detail && a.repeat == b.repeat && a.seed == b.seed;
  }
};
const std::vector<std::string>& shape_kinds();
Mesh make_shape(const Shape& shape);

// Reads OBJ, glTF 2.0 or the older binary models. Files that belong to it are taken through `read`, which gets the name as it is
// written in the model.
struct ModelFile {
  Mesh mesh;
  struct Material {
    std::string name;
    Vec3 color{0.8F, 0.8F, 0.8F};
    float alpha = 1;
    Vec3 specular;
    float shininess = 0;
    std::string picture;  // names of files, or empty
    std::string normals;
  };
  std::vector<Material> materials;
};
using ReadPart = std::function<std::string(const std::string& name)>;
ModelFile read_model(std::string_view file, const std::string& name, const ReadPart& read, const Report& report);

// The text format OBJ, with a library of materials. `material_file` is the name that the model uses for it.
std::string write_obj(const ModelFile& model, const std::string& material_file);
std::string write_mtl(const ModelFile& model);

}  // namespace lanthorn
