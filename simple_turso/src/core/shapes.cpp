// The built-in bodies. A corner is shared by triangles only where the surface is smooth.
#include <algorithm>
#include <cmath>

#include "figure.h"
#include "lanthorn/mesh.h"

namespace lanthorn {
namespace {

Vertex vertex(const Vec3& position, const Vec3& normal, const Vec2& uv) {
  Vertex v;
  v.position = position;
  v.normal = normal;
  v.uv = uv;
  return v;
}

std::uint32_t corner(std::size_t number) { return static_cast<std::uint32_t>(number); }

// A plane figure seen from its outer side: a and b are the directions to the right and to the top.
void add_quad(Mesh& mesh, const Vec3& centre, const Vec3& a, const Vec3& b, const Vec2& repeat) {
  const std::uint32_t first = corner(mesh.vertices.size());
  // In a left-handed world, right x up points away from the viewer, so the normal is the other way round.
  const Vec3 normal = normalize(cross(b, a));
  mesh.vertices.push_back(vertex(centre - a - b, normal, {0, repeat.y}));
  mesh.vertices.push_back(vertex(centre - a + b, normal, {0, 0}));
  mesh.vertices.push_back(vertex(centre + a + b, normal, {repeat.x, 0}));
  mesh.vertices.push_back(vertex(centre + a - b, normal, {repeat.x, repeat.y}));
  for (const std::uint32_t i : {0U, 1U, 2U, 0U, 2U, 3U}) mesh.indices.push_back(first + i);
}

// A net of (columns + 1) x (rows + 1) corners. `at` gets both places from 0 to 1: the first one goes to the right, the second one down.
template <typename At>
void add_net(Mesh& mesh, int columns, int rows, const At& at) {
  const std::uint32_t first = corner(mesh.vertices.size());
  for (int r = 0; r <= rows; ++r) {
    for (int c = 0; c <= columns; ++c) {
      // The last column gets exactly the angle of the first one, so that no gap can open.
      mesh.vertices.push_back(at(static_cast<float>(c) / static_cast<float>(columns), static_cast<float>(r) / static_cast<float>(rows)));
    }
  }
  const std::uint32_t width = corner(static_cast<std::size_t>(columns) + 1);
  for (std::uint32_t r = 0; r < corner(static_cast<std::size_t>(rows)); ++r) {
    for (std::uint32_t c = 0; c + 1 < width; ++c) {
      const std::uint32_t top = first + r * width + c;
      for (const std::uint32_t i : {top + width, top, top + 1, top + width, top + 1, top + width + 1}) mesh.indices.push_back(i);
    }
  }
}

// Unit circle, seen from outside: grows to the right.
Vec2 around(float share) {
  const float angle = (share >= 1.0F ? 0.0F : share) * 2.0F * kPi;
  return {std::sin(angle), -std::cos(angle)};
}

// A disc at a height, facing up or down.
void add_disc(Mesh& mesh, float radius_x, float radius_z, float height, bool up, int segments, float repeat) {
  const std::uint32_t first = corner(mesh.vertices.size());
  const Vec3 normal{0, up ? 1.0F : -1.0F, 0};
  const auto uv = [&](float x, float z) { return repeat > 0 ? Vec2{x * repeat, -z * repeat} : Vec2{0.5F + x / (2 * radius_x), 0.5F - z / (2 * radius_z)}; };
  mesh.vertices.push_back(vertex({0, height, 0}, normal, uv(0, 0)));
  for (int i = 0; i < segments; ++i) {
    const Vec2 p = around(static_cast<float>(i) / static_cast<float>(segments));
    mesh.vertices.push_back(vertex({p.x * radius_x, height, p.y * radius_z}, normal, uv(p.x * radius_x, p.y * radius_z)));
  }
  for (int i = 0; i < segments; ++i) {
    const std::uint32_t a = first + 1 + corner(static_cast<std::size_t>(i));
    const std::uint32_t b = first + 1 + corner(static_cast<std::size_t>((i + 1) % segments));
    mesh.indices.insert(mesh.indices.end(), {first, up ? b : a, up ? a : b});
  }
}

void add_box(Mesh& mesh, const Vec3& size, float repeat) {
  const Vec3 half = size * 0.5F;
  const auto side = [&](const Vec3& out, const Vec3& right, const Vec3& up) {
    const Vec3 a = right * half;
    const Vec3 b = up * half;
    const float width = std::fabs(dot(right, size));
    const float height = std::fabs(dot(up, size));
    add_quad(mesh, out * half, a, b, repeat > 0 ? Vec2{width * repeat, height * repeat} : Vec2{1, 1});
  };
  side({0, 0, -1}, {1, 0, 0}, {0, 1, 0});
  side({0, 0, 1}, {-1, 0, 0}, {0, 1, 0});
  side({1, 0, 0}, {0, 0, 1}, {0, 1, 0});
  side({-1, 0, 0}, {0, 0, -1}, {0, 1, 0});
  side({0, 1, 0}, {1, 0, 0}, {0, 0, 1});
  side({0, -1, 0}, {1, 0, 0}, {0, 0, -1});
}

void add_sphere(Mesh& mesh, const Vec3& size, int segments, float repeat) {
  const Vec3 half = size * 0.5F;
  const Vec2 times = repeat > 0 ? Vec2{size.x * kPi * repeat, size.y * kPi * 0.5F * repeat} : Vec2{1, 1};
  add_net(mesh, segments, std::max(2, segments / 2), [&](float u, float v) {
    const Vec2 p = around(u);
    const float ring = v >= 1.0F ? 0.0F : std::sin(v * kPi);
    const Vec3 unit{p.x * ring, std::cos(v * kPi), p.y * ring};
    return vertex(unit * half, normalize({unit.x * half.y * half.z, unit.y * half.x * half.z, unit.z * half.x * half.y}, unit), {u * times.x, v * times.y});
  });
}

// A cylinder, or a cone if `top` is 0; `top` is the width at the upper end compared with the lower one.
void add_tube(Mesh& mesh, const Vec3& size, float top, int segments, float repeat) {
  const Vec3 half = size * 0.5F;
  const Vec2 times = repeat > 0 ? Vec2{size.x * kPi * repeat, size.y * repeat} : Vec2{1, 1};
  // A cone has several rings, because normals near a point cannot be interpolated well over a long triangle.
  add_net(mesh, segments, top < 1 ? 4 : 1, [&](float u, float v) {
    const Vec2 p = around(u);
    const float width = mix(top, 1.0F, v);
    const float slope = (1.0F - top) / size.y;
    const Vec3 normal = normalize({p.x / half.x, slope, p.y / half.z}, {0, 1, 0});
    return vertex({p.x * half.x * width, half.y - v * size.y, p.y * half.z * width}, normal, {u * times.x, v * times.y});
  });
  add_disc(mesh, half.x, half.z, -half.y, false, segments, repeat);
  if (top > 0) add_disc(mesh, half.x * top, half.z * top, half.y, true, segments, repeat);
}

// A ring around the y axis; size.y is its height. Flat rings have a round section, high ones an oval one that leaves a hole.
void add_torus(Mesh& mesh, const Vec3& size, int segments, float repeat) {
  const float high = size.y * 0.5F;
  const float thick = std::min(high, std::min(size.x, size.z) * 0.2F);
  const float wide_x = size.x * 0.5F - thick;
  const float wide_z = size.z * 0.5F - thick;
  const Vec2 times = repeat > 0 ? Vec2{size.x * kPi * repeat, size.y * kPi * repeat} : Vec2{1, 1};
  add_net(mesh, segments, std::max(3, segments / 2), [&](float u, float v) {
    const Vec2 p = around(u);
    const float angle = (v >= 1.0F ? 0.0F : v) * 2.0F * kPi;
    const float out = std::cos(angle);
    const float up = -std::sin(angle);
    // The section grows outwards on both axes, so the outline of the hole is an ellipse like the outer one.
    const Vec3 around_ring{p.y * -wide_x, 0, p.x * wide_z};
    const Vec3 across = normalize(Vec3{p.x * thick * up, high * out, p.y * thick * up});
    const Vec3 outwards{p.x * out / thick, up / high, p.y * out / thick};
    Vec3 normal = normalize(cross(around_ring, across), outwards);
    if (dot(normal, outwards) < 0) normal = -normal;
    return vertex({p.x * (wide_x + out * thick), up * high, p.y * (wide_z + out * thick)}, normal, {u * times.x, v * times.y});
  });
}

// A stem with leaves, in three levels of detail. The body fills the size and stands in its middle.
Mesh plant(const Shape& shape) {
  Mesh mesh;
  mesh.materials = {"bark", "leaves"};
  const float reach = std::max({shape.size.x, shape.size.y, shape.size.z});
  const int segments[3] = {8, 5, 3};
  const int leaves[3] = {72, 24, 8};
  const float widths[3] = {0.13F, 0.22F, 0.36F};
  const float distances[3] = {0, 10, 32};
  for (int level = 0; level < 3; ++level) {
    Detail detail;
    detail.distance = distances[level] * reach;
    std::uint32_t first = corner(mesh.indices.size());
    const std::size_t stem = mesh.vertices.size();
    add_tube(mesh, {0.12F, 0.7F, 0.12F}, 0.35F, segments[level], 0);
    for (std::size_t i = stem; i < mesh.vertices.size(); ++i) mesh.vertices[i].position.y -= 0.15F;  // from -0.5 to 0.2
    detail.parts.push_back({first, corner(mesh.indices.size()) - first, 0});
    first = corner(mesh.indices.size());
    // Every level starts with the same random numbers, so the coarse leaves are where fine ones are.
    Random random(shape.seed);
    for (int i = 0; i < leaves[level]; ++i) {
      const float width = widths[level] * random.between(0.7F, 1.0F);
      const Vec3 out = random.direction();
      const float far = random.between(0.4F, 1.0F);
      const Vec3 room = Vec3{0.5F, 0.35F, 0.5F} - Vec3{1, 1, 1} * (width * 0.75F);
      const Vec3 centre = Vec3{0, 0.15F, 0} + out * room * far;
      const Vec3 facing = normalize(out + random.direction() * 0.6F, {0, 1, 0});
      const Vec3 right = perpendicular(facing);
      const std::size_t begin = mesh.vertices.size();
      add_quad(mesh, centre, right * (width * 0.5F), cross(right, facing) * (width * 0.5F), {1, 1});
      // Leaves are lit like the round body that they form together; that is calmer than a normal for each of them.
      for (std::size_t k = begin; k < mesh.vertices.size(); ++k) mesh.vertices[k].normal = normalize(out + Vec3{0, 0.4F, 0}, {0, 1, 0});
    }
    detail.parts.push_back({first, corner(mesh.indices.size()) - first, 1});
    mesh.details.push_back(detail);
  }
  for (Vertex& v : mesh.vertices) {
    v.position = v.position * shape.size;
    v.normal = normalize({v.normal.x / shape.size.x, v.normal.y / shape.size.y, v.normal.z / shape.size.z}, {0, 1, 0});
  }
  return mesh;
}

}  // namespace

const std::vector<std::string>& shape_kinds() {
  static const std::vector<std::string> kinds{"box", "cone", "cylinder", "figure", "plane", "plant", "sphere", "torus"};
  return kinds;
}

Mesh make_shape(const Shape& shape) {
  const std::vector<std::string>& kinds = shape_kinds();
  if (std::find(kinds.begin(), kinds.end(), shape.kind) == kinds.end()) throw Error("there is no shape '" + shape.kind + "'");
  const Vec3& size = shape.size;
  if (!finite(size) || size.x <= 0 || size.y <= 0 || size.z <= 0) throw Error("the size of a shape must be above 0");
  if (std::max({size.x, size.y, size.z}) > 1e6F || std::min({size.x, size.y, size.z}) < 1e-6F) throw Error("the size of a shape must be from 0.000001 to 1000000");
  if (shape.detail != 0 && (shape.detail < 3 || shape.detail > 256)) throw Error("the detail of a shape must be 0 or from 3 to 256");
  if (!(shape.repeat >= 0 && shape.repeat <= 1000)) throw Error("the repeat of a shape must be from 0 to 1000");
  const int segments = shape.detail == 0 ? 32 : shape.detail;

  Mesh mesh;
  if (shape.kind == "plant") {
    mesh = plant(shape);
  } else if (shape.kind == "figure") {
    mesh = make_figure(shape);
  } else {
    mesh.materials = {"surface"};
    if (shape.kind == "box") {
      add_box(mesh, size, shape.repeat);
    } else if (shape.kind == "plane") {
      add_quad(mesh, {}, {size.x * 0.5F, 0, 0}, {0, 0, size.z * 0.5F}, shape.repeat > 0 ? Vec2{size.x * shape.repeat, size.z * shape.repeat} : Vec2{1, 1});
    } else if (shape.kind == "sphere") {
      add_sphere(mesh, size, segments, shape.repeat);
    } else if (shape.kind == "cylinder") {
      add_tube(mesh, size, 1, segments, shape.repeat);
    } else if (shape.kind == "cone") {
      add_tube(mesh, size, 0, segments, shape.repeat);
    } else {
      add_torus(mesh, size, segments, shape.repeat);
    }
    mesh.details.push_back({0, {{0, corner(mesh.indices.size()), 0}}});
  }
  mesh.finish();
  return mesh;
}

}  // namespace lanthorn
