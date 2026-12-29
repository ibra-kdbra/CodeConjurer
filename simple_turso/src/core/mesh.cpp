#include "lanthorn/mesh.h"

#include <algorithm>
#include <numeric>

namespace lanthorn {
namespace {

bool all_finite(const Vertex& v) {
  return lanthorn::finite(v.position) && lanthorn::finite(v.normal) && std::isfinite(v.uv.x) && std::isfinite(v.uv.y) && std::isfinite(v.tangent.x) &&
         std::isfinite(v.tangent.y) && std::isfinite(v.tangent.z) && std::isfinite(v.tangent.w);
}

struct Wide {
  double x, y, z;
};
Wide wide(const Vec3& a, const Vec3& b) { return {double{a.x} - b.x, double{a.y} - b.y, double{a.z} - b.z}; }
Wide cross(const Wide& a, const Wide& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const Wide& a, const Wide& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}  // namespace

bool hit_triangle(const Ray& ray, const Vec3& a, const Vec3& b, const Vec3& c, float longest, float* distance) {
  const Wide direction{ray.direction.x, ray.direction.y, ray.direction.z};
  const Wide to_a = wide(a, ray.origin);
  const Wide to_b = wide(b, ray.origin);
  const Wide to_c = wide(c, ray.origin);
  // The volumes between the ray and each edge have the same sign exactly if the ray goes through the triangle. An edge that two
  // triangles share gives the same number for both, so no ray slips through between them.
  const double u = dot(cross(to_c, to_b), direction);
  const double v = dot(cross(to_a, to_c), direction);
  const double w = dot(cross(to_b, to_a), direction);
  if ((u < 0 || v < 0 || w < 0) && (u > 0 || v > 0 || w > 0)) return false;
  const double sum = u + v + w;
  if (sum == 0) return false;  // in the plane of the triangle, or the triangle has no area
  const auto along = [&](double Wide::*axis) { return (u * (to_a.*axis) + v * (to_b.*axis) + w * (to_c.*axis)) / sum; };
  const Wide hit{along(&Wide::x), along(&Wide::y), along(&Wide::z)};
  const double t = dot(hit, direction) / dot(direction, direction);
  const auto rounded = static_cast<float>(t);
  if (!(t >= 0) || !(rounded <= longest)) return false;
  *distance = rounded;
  return true;
}

bool may_hit(const Ray& ray, const Box& box, float longest) {
  double from = 0;
  double to = longest * (1 + 1e-6);  // distances are rounded to single precision
  for (int i = 0; i < 3; ++i) {
    const double origin = ray.origin[i];
    const double direction = ray.direction[i];
    if (direction == 0) {
      if (origin < box.low[i] || origin > box.high[i]) return false;
      continue;
    }
    double first = (box.low[i] - origin) / direction;
    double second = (box.high[i] - origin) / direction;
    if (first > second) std::swap(first, second);
    // A few units in the last place of double precision, far below those of the box itself.
    from = std::max(from, first - std::fabs(first) * 1e-14);
    to = std::min(to, second + std::fabs(second) * 1e-14);
  }
  return from <= to;
}

std::size_t Mesh::triangles(std::size_t detail) const {
  std::size_t count = 0;
  for (const Part& part : details[detail].parts) count += part.count / 3;
  return count;
}

int Mesh::bone(std::string_view name) const {
  const auto found = std::find_if(bones.begin(), bones.end(), [&](const Bone& bone) { return bone.name == name; });
  return found == bones.end() ? -1 : static_cast<int>(found - bones.begin());
}

void Mesh::check() const {
  if (details.empty()) throw Error("no level of detail");
  if (vertices.size() > 0xFFFFFFFFU || indices.size() > 0xFFFFFFFFU) throw Error("too many vertices");
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    if (!all_finite(vertices[i])) throw Error("vertex " + std::to_string(i) + " has a number that is not finite");
  }
  for (const std::uint32_t index : indices) {
    if (index >= vertices.size()) throw Error("index " + std::to_string(index) + " of " + std::to_string(vertices.size()) + " vertices");
  }
  float last = 0;
  for (const Detail& detail : details) {
    if (!std::isfinite(detail.distance) || detail.distance < last) throw Error("the distances of the levels of detail do not grow");
    last = detail.distance;
    for (const Part& part : detail.parts) {
      if (part.count % 3 != 0) throw Error("a part does not consist of whole triangles");
      if (std::uint64_t{part.first} + part.count > indices.size()) throw Error("a part reaches beyond the last index");
      if (part.material >= materials.size()) throw Error("material " + std::to_string(part.material) + " of " + std::to_string(materials.size()));
    }
  }
  if (bones.size() > static_cast<std::size_t>(kMostBones)) {
    throw Error(std::to_string(bones.size()) + " bones, " + std::to_string(kMostBones) + " are possible");
  }
  for (std::size_t i = 0; i < bones.size(); ++i) {
    const Bone& bone = bones[i];
    if (bone.parent < -1 || bone.parent >= static_cast<int>(i)) throw Error("bone '" + bone.name + "' does not come after its parent");
    if (!lanthorn::finite(bone.rest) || !lanthorn::finite(bone.to_bone)) throw Error("bone '" + bone.name + "' has a number that is not finite");
  }
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    std::uint32_t sum = 0;
    for (std::size_t k = 0; k < 4; ++k) {
      sum += vertices[i].weights[k];
      if (vertices[i].weights[k] != 0 && vertices[i].bones[k] >= bones.size()) {
        throw Error("vertex " + std::to_string(i) + " belongs to bone " + std::to_string(vertices[i].bones[k]) + " of " + std::to_string(bones.size()));
      }
    }
    if (sum != (bones.empty() ? 0U : 65535U)) throw Error("the weights of vertex " + std::to_string(i) + " do not add up");
  }
}

// Vertices without a normal get the mean of their triangles, weighted by area.
void Mesh::add_normals() {
  std::vector<Vec3> sums;
  for (const Vertex& vertex : vertices) {
    if (vertex.normal == Vec3{}) {
      sums.resize(vertices.size());
      break;
    }
  }
  if (!sums.empty()) {
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
      const std::uint32_t* const t = &indices[i];
      const Vec3 normal = normalize(cross(vertices[t[1]].position - vertices[t[0]].position, vertices[t[2]].position - vertices[t[0]].position)) *
                          length(cross(vertices[t[1]].position - vertices[t[0]].position, vertices[t[2]].position - vertices[t[0]].position));
      if (!lanthorn::finite(normal)) continue;
      for (int k = 0; k < 3; ++k) sums[t[k]] += normal;
    }
  }
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    Vec3& normal = vertices[i].normal;
    if (normal == Vec3{}) normal = sums[i];
    normal = normalize(normal, {0, 1, 0});
  }
}

// The direction of growing u on each surface, mixed over the triangles of a vertex.
void Mesh::add_tangents() {
  std::vector<Vec3> along;
  std::vector<Vec3> upwards;
  for (const Vertex& vertex : vertices) {
    if (vertex.tangent == Vec4{}) {
      along.resize(vertices.size());
      upwards.resize(vertices.size());
      break;
    }
  }
  if (!along.empty()) {
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
      const Vertex& a = vertices[indices[i]];
      const Vertex& b = vertices[indices[i + 1]];
      const Vertex& c = vertices[indices[i + 2]];
      const Vec3 p = b.position - a.position;
      const Vec3 q = c.position - a.position;
      const Vec2 s{b.uv.x - a.uv.x, b.uv.y - a.uv.y};
      const Vec2 t{c.uv.x - a.uv.x, c.uv.y - a.uv.y};
      const float turn = s.x * t.y - t.x * s.y;
      if (turn == 0) continue;
      const float sign = turn > 0 ? 1.0F : -1.0F;
      const Vec3 to_right = normalize((p * t.y - q * s.y) * sign);
      const Vec3 to_top = normalize((p * t.x - q * s.x) * sign);  // against growing v
      for (int k = 0; k < 3; ++k) {
        along[indices[i + static_cast<std::size_t>(k)]] += to_right;
        upwards[indices[i + static_cast<std::size_t>(k)]] += to_top;
      }
    }
  }
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    Vertex& vertex = vertices[i];
    Vec3 tangent{vertex.tangent.x, vertex.tangent.y, vertex.tangent.z};
    float side = vertex.tangent.w < 0 ? -1.0F : 1.0F;
    if (vertex.tangent == Vec4{}) {
      tangent = along[i];
      side = lanthorn::dot(lanthorn::cross(vertex.normal, tangent), upwards[i]) < 0 ? -1.0F : 1.0F;
    }
    tangent = normalize(tangent - vertex.normal * lanthorn::dot(vertex.normal, tangent), perpendicular(vertex.normal));
    vertex.tangent = {tangent.x, tangent.y, tangent.z, side};
  }
}

void Mesh::finish() {
  check();
  add_normals();
  add_tangents();
  box_ = Box();
  for (const std::uint32_t index : indices) box_.add(vertices[index].position);
  bone_boxes_.assign(bones.size(), Box());
  if (has_bones()) {
    for (const std::uint32_t index : indices) {
      const Vertex& vertex = vertices[index];
      for (std::size_t k = 0; k < 4; ++k) {
        if (vertex.weights[k] != 0) bone_boxes_[vertex.bones[k]].add(bones[vertex.bones[k]].to_bone.point(vertex.position));
      }
    }
  }
  build_index();
}

// A tree of boxes. Triangles are split at the middle of the longest side of the box around their centres.
void Mesh::build_index() {
  order_.clear();
  nodes_.clear();
  for (const Part& part : details[0].parts) {
    for (std::uint32_t i = 0; i < part.count; i += 3) order_.push_back(part.first + i);
  }
  if (order_.empty()) return;
  const auto corner = [&](std::uint32_t triangle, std::uint32_t k) -> const Vec3& { return vertices[indices[triangle + k]].position; };
  const auto centre = [&](std::uint32_t triangle) { return corner(triangle, 0) * (1 / 3.0F) + corner(triangle, 1) * (1 / 3.0F) + corner(triangle, 2) * (1 / 3.0F); };
  struct Range {
    std::uint32_t begin, end, parent;
  };
  std::vector<Range> open{{0, static_cast<std::uint32_t>(order_.size()), 0}};
  while (!open.empty()) {
    const Range range = open.back();
    open.pop_back();
    const auto self = static_cast<std::uint32_t>(nodes_.size());
    if (self != 0 && range.parent != self - 1) nodes_[range.parent].first = self;  // the second child
    Node node{};
    Box centres;
    for (std::uint32_t i = range.begin; i < range.end; ++i) {
      for (std::uint32_t k = 0; k < 3; ++k) node.box.add(corner(order_[i], k));
      centres.add(centre(order_[i]));
    }
    const std::uint32_t count = range.end - range.begin;
    const Vec3 size = centres.high - centres.low;
    const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    if (count <= 4 || !(size[axis] > 0)) {
      node.first = range.begin;
      node.count = count;
      nodes_.push_back(node);
      continue;
    }
    nodes_.push_back(node);
    const float middle = centres.low[axis] * 0.5F + centres.high[axis] * 0.5F;
    const auto begin = order_.begin() + range.begin;
    const auto end = order_.begin() + range.end;
    auto split = std::partition(begin, end, [&](std::uint32_t t) { return centre(t)[axis] < middle; });
    if (split == begin || split == end) {
      split = begin + count / 2;
      std::nth_element(begin, split, end, [&](std::uint32_t a, std::uint32_t b) { return centre(a)[axis] < centre(b)[axis]; });
    }
    const auto border = static_cast<std::uint32_t>(split - order_.begin());
    open.push_back({border, range.end, self});
    open.push_back({range.begin, border, self});  // taken next, so it follows its parent
  }
}

bool Mesh::hit(const Ray& ray, float longest, TriangleHit* result) const {
  if (nodes_.empty()) return false;
  bool found = false;
  std::vector<std::uint32_t> open{0};
  while (!open.empty()) {
    const std::uint32_t self = open.back();
    open.pop_back();
    const Node& node = nodes_[self];
    if (!may_hit(ray, node.box, longest)) continue;
    if (node.count == 0) {
      open.push_back(node.first);
      open.push_back(self + 1);
      continue;
    }
    for (std::uint32_t i = node.first; i < node.first + node.count; ++i) {
      const std::uint32_t triangle = order_[i];
      float distance = 0;
      if (!hit_triangle(ray, vertices[indices[triangle]].position, vertices[indices[triangle + 1]].position, vertices[indices[triangle + 2]].position, longest,
                        &distance)) {
        continue;
      }
      // Of two triangles at the same distance the first one of the mesh wins, whatever the order of the tree is.
      if (found && distance == result->distance && triangle > result->triangle) continue;
      *result = {distance, triangle};
      longest = distance;
      found = true;
    }
  }
  return found;
}

std::size_t Mesh::memory() const {
  return sizeof(Mesh) + vertices.size() * sizeof(Vertex) + indices.size() * 4 + nodes_.size() * sizeof(Node) + order_.size() * 4 + bones.size() * (sizeof(Bone) + sizeof(Box));
}

}  // namespace lanthorn
