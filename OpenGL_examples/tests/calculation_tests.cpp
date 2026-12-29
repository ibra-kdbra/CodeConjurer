// Everything that can be checked without OpenGL.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>

#include "kit/camera.h"
#include "kit/commandline.h"
#include "kit/controls.h"
#include "kit/error.h"
#include "kit/heightgrid.h"
#include "kit/image.h"
#include "kit/noise.h"
#include "kit/shapes.h"
#include "kit/strokes.h"
#include "lod_terrain/rings.h"
#include "magic_effects/lightning.h"
#include "mouse_control/turntable.h"
#include "terrain_camera/walker.h"
#include "tree/growth.h"

namespace {

using glm::vec2;
using glm::vec3;

// ---------------------------------------------------------------- noise

TEST(Noise, IsTheSameForTheSamePlaceAndSeed) {
  const kit::Noise a(5), b(5), c(6);
  int different = 0;
  for (int i = 0; i < 500; ++i) {
    const double x = i * 0.37 - 90, y = i * -0.61 + 40;
    EXPECT_EQ(a.at(x, y), b.at(x, y));
    different += a.at(x, y) != c.at(x, y);
  }
  EXPECT_GT(different, 450);
}

TEST(Noise, HasNoJumps) {
  const kit::Noise noise(3);
  // The slope of the noise is limited, so a step of 0.001 can only change it a little.
  auto check = [&](double x, double y) {
    EXPECT_LT(std::abs(noise.at(x, y) - noise.at(x + 0.001, y)), 0.006) << x << " " << y;
    EXPECT_LT(std::abs(noise.at(x, y) - noise.at(x, y + 0.001)), 0.006) << x << " " << y;
  };
  for (double x = -10000; x <= 10000; x += 3.7) check(x, x * 0.31);
  for (int whole = -5; whole <= 5; ++whole)  // across the corners of the grid, zero and minus one included
    for (double y = -2; y <= 2; y += 0.05) {
      check(whole - 0.0005, y);
      check(y, whole - 0.0005);
    }
}

TEST(Noise, StaysInsideItsLimitsAndUsesThem) {
  const kit::Noise noise(1);
  float least = 0, most = 0;
  for (int y = 0; y < 300; ++y)
    for (int x = 0; x < 300; ++x) {
      const float value = noise.at(x * 0.173, y * 0.191), sum = noise.layers(x * 0.173, y * 0.191, 6);
      ASSERT_LE(std::abs(value), 1);
      ASSERT_LE(std::abs(sum), 1);
      least = std::min(least, value);
      most = std::max(most, value);
    }
  EXPECT_LT(least, -0.7);
  EXPECT_GT(most, 0.7);
}

TEST(Noise, TakesEveryNumber) {
  const kit::Noise noise(9);
  const double inf = std::numeric_limits<double>::infinity();
  for (const double x : {0.0, -0.0, 1e9, -1e9, 2147483647.5, -2147483648.5, 1e18, -1e300, 1e308, 5e-324})
    for (const double y : {0.3, -7e15, 1e200}) {
      const float value = noise.at(x, y);
      EXPECT_TRUE(std::isfinite(value)) << x << " " << y;
      EXPECT_LE(std::abs(value), 1);
    }
  EXPECT_EQ(noise.at(inf, 0), 0);
  EXPECT_EQ(noise.at(0, std::nan("")), 0);
  EXPECT_EQ(noise.layers(1, 1, 0), 0);
}

TEST(Noise, RandomNumbersKeepTheirLimitsAndAreSpreadEvenly) {
  kit::Random random(4);
  std::array<int, 10> count{};
  vec3 middle(0);
  for (int i = 0; i < 100000; ++i) {
    const float value = random.in(-3, 7);
    ASSERT_GE(value, -3);
    ASSERT_LT(value, 7);
    ++count[size_t(value + 3)];
    const vec3 way = random.direction();
    ASSERT_NEAR(glm::length(way), 1, 1e-4);
    middle += way / 100000.0f;
    ASSERT_LT(random.below(3), 3);
  }
  for (const int n : count) EXPECT_NEAR(n, 10000, 500);
  EXPECT_LT(glm::length(middle), 0.02);
}

// ---------------------------------------------------------------- shapes

struct Less {
  bool operator()(const vec3& a, const vec3& b) const {
    return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
  }
};

// Edges by place, not by index: corners that lie on each other count as one. Triangles without area are left out.
std::map<std::pair<int, int>, int> edgesOf(const kit::MeshData& mesh) {
  std::map<vec3, int, Less> places;
  auto number = [&](uint32_t index) {
    const vec3 p = mesh.vertices.at(index).position + vec3(0);  // + 0 makes -0 to 0
    return places.emplace(p, int(places.size())).first->second;
  };
  std::map<std::pair<int, int>, int> edges;
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    const int c[3] = {number(mesh.indices[i]), number(mesh.indices[i + 1]), number(mesh.indices[i + 2])};
    if (c[0] == c[1] || c[1] == c[2] || c[2] == c[0]) continue;
    for (int j = 0; j < 3; ++j) ++edges[{c[j], c[(j + 1) % 3]}];
  }
  return edges;
}

// In a closed surface every edge has exactly one neighbour that runs along it the other way.
bool closed(const kit::MeshData& mesh) {
  const auto edges = edgesOf(mesh);
  for (const auto& [edge, count] : edges) {
    const auto other = edges.find({edge.second, edge.first});
    if (count != 1 || other == edges.end() || other->second != 1) return false;
  }
  return !edges.empty();
}

void checkMesh(const kit::MeshData& mesh, const std::function<vec3(vec3)>& outwards, float leastAgreement) {
  ASSERT_EQ(mesh.indices.size() % 3, 0u);
  for (const kit::Vertex& vertex : mesh.vertices) ASSERT_NEAR(glm::length(vertex.normal), 1, 1e-4);
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    kit::Vertex corner[3];
    for (size_t j = 0; j < 3; ++j) {
      ASSERT_LT(mesh.indices[i + j], mesh.vertices.size());
      corner[j] = mesh.vertices[mesh.indices[i + j]];
    }
    const vec3 area = glm::cross(corner[1].position - corner[0].position, corner[2].position - corner[0].position);
    ASSERT_GT(glm::length(area), 0) << "triangle " << i / 3;
    const vec3 facing = glm::normalize(area);
    const vec3 middle = (corner[0].position + corner[1].position + corner[2].position) / 3.0f;
    EXPECT_GT(glm::dot(facing, outwards(middle)), 0) << "triangle " << i / 3;
    for (const kit::Vertex& vertex : corner) EXPECT_GT(glm::dot(facing, vertex.normal), leastAgreement) << "triangle " << i / 3;
  }
}

const auto kFromCentre = [](vec3 p) { return p; };

TEST(Shapes, Box) {
  const kit::MeshData mesh = kit::box({1, 2, 3});
  checkMesh(mesh, kFromCentre, 0.999f);
  EXPECT_TRUE(closed(mesh));
  for (const kit::Vertex& vertex : mesh.vertices) EXPECT_EQ(glm::abs(vertex.position), vec3(0.5f, 1, 1.5f));
}

TEST(Shapes, SphereOfEverySize) {
  for (const auto& [segments, rings] : {std::pair{3, 2}, {4, 2}, {5, 9}, {28, 14}, {200, 100}}) {
    SCOPED_TRACE(segments);
    const kit::MeshData mesh = kit::sphere(2, segments, rings);
    checkMesh(mesh, kFromCentre, segments < 5 ? 0.0f : 0.3f);
    EXPECT_TRUE(closed(mesh));
    EXPECT_EQ(mesh.indices.size(), size_t(segments) * size_t(rings - 1) * 6);
    for (const kit::Vertex& vertex : mesh.vertices) ASSERT_NEAR(glm::length(vertex.position), 2, 1e-5);
  }
}

TEST(Shapes, LargeSphere) {
  const kit::MeshData mesh = kit::sphere(1, 1000, 1000);
  EXPECT_EQ(mesh.vertices.size(), 1001u * 1001u);
  EXPECT_EQ(mesh.indices.size(), 1000u * 999u * 6u);
  uint32_t most = 0;
  for (const uint32_t index : mesh.indices) most = std::max(most, index);
  EXPECT_LT(most, mesh.vertices.size());
}

TEST(Shapes, ConesAndCylinders) {
  for (const auto& [low, high] : {std::pair{1.0f, 1.0f}, {1.0f, 0.0f}, {0.4f, 0.9f}, {2.0f, 0.1f}})
    for (const int segments : {3, 5, 24, 1000}) {
      SCOPED_TRACE(testing::Message() << low << " " << high << " " << segments);
      const kit::MeshData mesh = kit::cone(low, high, 2, segments);
      checkMesh(mesh, [](vec3 p) { return p - vec3(0, 0.6f, 0); }, segments == 3 ? 0.3f : 0.7f);
      EXPECT_TRUE(closed(mesh));
    }
}

TEST(Shapes, PlaneHasOneBorder) {
  for (const auto& [columns, rows] : {std::pair{1, 1}, {3, 7}, {7, 3}, {1000, 2}}) {
    const kit::MeshData mesh = kit::plane(4, 6, columns, rows);
    checkMesh(mesh, [](vec3) { return vec3(0, 1, 0); }, 0.999f);
    int open = 0;
    const auto edges = edgesOf(mesh);
    for (const auto& [edge, count] : edges) {
      EXPECT_EQ(count, 1);
      open += edges.count({edge.second, edge.first}) == 0;
    }
    EXPECT_EQ(open, 2 * (columns + rows));
  }
  // uv (0, 0) is the corner that is on the left and near for somebody who looks along -z.
  const kit::Vertex first = kit::plane(4, 6).vertices[0];
  EXPECT_EQ(first.position, vec3(-2, 0, 3));
  EXPECT_EQ(first.uv, vec2(0));
}

TEST(Shapes, FacetsHaveTheNormalOfTheirTriangle) {
  const kit::MeshData mesh = kit::faceted(kit::sphere(1, 9, 6));
  checkMesh(mesh, kFromCentre, 0.9999f);
  EXPECT_TRUE(closed(mesh));
}

TEST(Shapes, PlacementAlsoTurnsTheNormals) {
  kit::MeshData mesh;
  glm::mat4 flat = glm::scale(glm::translate(glm::mat4(1), vec3(5, 0, 0)), vec3(3, 0.2f, 1));
  mesh.add(kit::sphere(1, 24, 12), flat, vec3(0.5f));
  mesh.add(kit::sphere(1, 24, 12), vec3(-5, 0, 0), vec3(0.2f));
  checkMesh(mesh, [](vec3 p) { return p.x > 0 ? (p - vec3(5, 0, 0)) / vec3(9, 0.04f, 1) : p + vec3(5, 0, 0); }, 0.3f);
  EXPECT_EQ(mesh.vertices.front().colour, vec3(0.5f));
  EXPECT_EQ(mesh.vertices.back().colour, vec3(0.2f));
}

TEST(Shapes, ImpossibleSizesAreRefused) {
  EXPECT_THROW(kit::sphere(1, 2, 2), kit::Error);
  EXPECT_THROW(kit::sphere(1, 3, 1), kit::Error);
  EXPECT_THROW(kit::sphere(1, 2000000000, 2000000000), kit::Error);
  EXPECT_THROW(kit::plane(1, 1, 0, 5), kit::Error);
  EXPECT_THROW(kit::plane(1, 1, 70000, 70000), kit::Error);
  EXPECT_THROW(kit::cone(1, 1, 1, 2), kit::Error);
}

// ---------------------------------------------------------------- ground

TEST(HeightGrid, SidesMayDiffer) {
  for (const auto& [columns, rows] : {std::pair{3, 7}, {7, 3}, {2, 2}, {33, 5}}) {
    const kit::HeightGrid ground(columns, rows, 2, [](float x, float z) { return 0.5f * x - 0.25f * z; });
    const kit::MeshData mesh = ground.mesh();
    checkMesh(mesh, [](vec3) { return vec3(0, 1, 0); }, 0.999f);
    EXPECT_EQ(mesh.vertices.size(), size_t(columns * rows));
    EXPECT_EQ(ground.halfSize(), vec2(float(columns - 1), float(rows - 1)));
    // An inclined plane is reproduced everywhere.
    for (float x = -ground.halfSize().x; x <= ground.halfSize().x; x += 0.37f)
      for (float z = -ground.halfSize().y; z <= ground.halfSize().y; z += 0.41f)
        ASSERT_NEAR(ground.at(x, z), 0.5f * x - 0.25f * z, 1e-4);
  }
}

TEST(HeightGrid, HeightLiesOnTheDrawnTriangles) {
  const kit::Noise noise(2);
  const kit::HeightGrid ground(20, 14, 1.5f, [&](float x, float z) { return 9 * noise.at(x * 0.3, z * 0.3); });
  const kit::MeshData mesh = ground.mesh();
  kit::Random random(1);
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    const vec3 a = mesh.vertices[mesh.indices[i]].position, b = mesh.vertices[mesh.indices[i + 1]].position,
               c = mesh.vertices[mesh.indices[i + 2]].position;
    for (int j = 0; j < 5; ++j) {
      float u = random.in(0, 1), v = random.in(0, 1);
      if (u + v > 1) u = 1 - u, v = 1 - v;
      const vec3 p = a + u * (b - a) + v * (c - a);
      ASSERT_NEAR(ground.at(p.x, p.z), p.y, 2e-4);
    }
  }
}

TEST(HeightGrid, PlacesOutsideAreMovedToTheBorder) {
  const kit::HeightGrid ground(4, 4, 1, [](float x, float z) { return x + 10 * z; });
  EXPECT_FLOAT_EQ(ground.at(100, 0), ground.at(1.5f, 0));
  EXPECT_FLOAT_EQ(ground.at(-1e30f, 1e30f), -1.5f + 15);
  EXPECT_TRUE(std::isfinite(ground.at(std::nanf(""), std::numeric_limits<float>::infinity())));
  EXPECT_THROW(kit::HeightGrid(1, 4, 1, [](float, float) { return 0.f; }), kit::Error);
}

TEST(HeightGrid, WallStandsOnTheBorderAndFacesInwards) {
  const kit::HeightGrid ground(9, 6, 1, [](float x, float z) { return std::sin(x) + std::cos(z); });
  const kit::MeshData wall = ground.wall(2, 1);
  checkMesh(wall, [](vec3 p) { return -vec3(p.x, 0, p.z); }, 0.999f);
  for (const kit::Vertex& vertex : wall.vertices) {
    const vec3 p = vertex.position;
    EXPECT_TRUE(std::abs(p.x) == 4.0f || std::abs(p.z) == 2.5f);
    const float above = p.y - ground.at(p.x, p.z);
    EXPECT_TRUE(std::abs(above - 2) < 1e-4 || std::abs(above + 1) < 1e-4);
  }
}

// ---------------------------------------------------------------- rings of lod_terrain

// Settles the corners as the shader does. The surface is closed if every edge that leads from one place to
// another is met by an edge that leads back; only the border of the terrain may stay open. Triangles whose
// corners lie on one line count as well: seen from the side they close the step between two rings.
void checkRings(const Rings& rings) {
  const float extent = rings.extent();
  std::unordered_map<uint64_t, uint32_t> places;
  std::vector<uint32_t> number;
  std::vector<vec2> settled, byNumber;
  for (const vec3& corner : rings.corners()) {
    const vec2 p = Rings::settle(corner, rings.centre(), extent) + 0.0f;  // makes -0 to 0
    ASSERT_TRUE(p.x >= 0 && p.y >= 0 && p.x <= extent && p.y <= extent);
    settled.push_back(p);
    uint64_t key = 0;
    static_assert(sizeof key == sizeof p);
    std::memcpy(&key, &p, sizeof key);
    const auto [place, isNew] = places.emplace(key, uint32_t(places.size()));
    if (isNew) byNumber.push_back(p);
    number.push_back(place->second);
  }
  std::vector<std::pair<uint64_t, int>> edges;  // smaller and larger number; +1 one way, -1 the other way
  double area = 0;
  for (size_t i = 0; i < rings.indices().size(); i += 3) {
    const uint32_t* index = &rings.indices()[i];
    const vec2 a = settled[index[0]], b = settled[index[1]], c = settled[index[2]];
    const double twice = double(b.y - a.y) * (c.x - a.x) - double(b.x - a.x) * (c.y - a.y);
    ASSERT_GE(twice, 0) << "a triangle is turned over";
    const vec3 &p = rings.corners()[index[0]], &q = rings.corners()[index[1]], &s = rings.corners()[index[2]];
    ASSERT_TRUE(std::max({p.x, q.x, s.x}) > 0 && std::max({p.y, q.y, s.y}) > 0 && std::min({p.x, q.x, s.x}) < extent &&
                std::min({p.y, q.y, s.y}) < extent)
        << "a triangle from outside of the terrain lies in the plane of the wall";
    area += twice / 2;
    for (int j = 0; j < 3; ++j) {
      const uint64_t from = number[index[j]], to = number[index[(j + 1) % 3]];
      if (from < to) edges.push_back({from << 32 | to, 1});
      if (from > to) edges.push_back({to << 32 | from, -1});
    }
  }
  // The triangles cover the terrain exactly once.
  ASSERT_NEAR(area, double(extent) * extent, 1e-3 * extent * extent);
  std::sort(edges.begin(), edges.end());
  for (size_t i = 0; i < edges.size();) {
    const uint64_t edge = edges[i].first;
    int open = 0;
    for (; i < edges.size() && edges[i].first == edge; ++i) open += edges[i].second;
    if (open == 0) continue;
    const vec2 a = byNumber[edge >> 32], b = byNumber[edge & 0xffffffff];
    const bool border = (a.x == b.x && (a.x == 0 || a.x == extent)) || (a.y == b.y && (a.y == 0 || a.y == extent));
    ASSERT_TRUE(border) << "open edge from " << a.x << "," << a.y << " to " << b.x << "," << b.y;
  }
}

TEST(Rings, FitAfterEveryMovement) {
  Rings rings(1024);
  kit::Random random(8);
  vec2 camera(512);
  for (int i = 0; i < 1000; ++i) {
    if (i % 3 == 0) camera = {random.in(-300, 1324), random.in(-300, 1324)};  // a jump
    else camera += vec2(random.in(-3, 3), random.in(-3, 3));
    rings.follow(camera);
    checkRings(rings);
    if (HasFatalFailure()) FAIL() << "camera at " << camera.x << " " << camera.y;
  }
}

TEST(Rings, FitAtSpecialPlaces) {
  Rings rings(1024);
  for (const float x : {0.0f, 1.0f, 2.0f, 63.999f, 64.0f, 512.0f, 1023.5f, 1024.0f, 1e9f, -1e9f})
    for (const float y : {0.0f, 511.9999f, 1024.0f}) {
      rings.follow({x, y});
      checkRings(rings);
      ASSERT_FALSE(HasFatalFailure()) << x << " " << y;
    }
}

TEST(Rings, NumberOfTrianglesHardlyDependsOnTheTerrain) {
  Rings small(256), large(16384);
  small.follow({10, 10});
  large.follow({9000, 200});
  EXPECT_LE(large.indices().size() / 3, size_t(large.levels()) * 2 * Rings::kCells * Rings::kCells);
  EXPECT_LT(large.indices().size() / 3, 80000u);
  EXPECT_GT(small.indices().size(), 0u);
}

TEST(Rings, GroundNearTheCameraIsTheFinestGrid) {
  Rings rings(1024);
  rings.follow({300.4f, 700.7f});
  for (const vec3& corner : rings.corners()) {
    const vec2 p(corner.x, corner.y);
    if (corner.z == 1 && glm::distance(p, rings.centre()) < 17) {
      EXPECT_EQ(Rings::settle(corner, rings.centre(), 1024), p);
    }
  }
}

TEST(Rings, MoveOnlyWhenNeeded) {
  Rings rings(1024);
  EXPECT_TRUE(rings.follow({100.2f, 100.2f}));
  EXPECT_FALSE(rings.follow({100.9f, 101.4f}));
  EXPECT_TRUE(rings.follow({102.1f, 101.4f}));
}

// ---------------------------------------------------------------- tree

bool same(const Tree& a, const Tree& b) {
  return a.pieces.size() == b.pieces.size() && a.pieces.back().to == b.pieces.back().to &&
         a.leaves.size() == b.leaves.size() && a.leaves.back().place == b.leaves.back().place;
}

TEST(Tree, SeedDecides) {
  EXPECT_TRUE(same(Growth(4).grow(), Growth(4).grow()));
  std::vector<Tree> trees;
  for (unsigned seed = 0; seed < 100; ++seed) trees.push_back(Growth(seed).grow());
  for (size_t i = 0; i < trees.size(); ++i)
    for (size_t j = i + 1; j < trees.size(); ++j) EXPECT_FALSE(same(trees[i], trees[j])) << i << " " << j;
  EXPECT_FALSE(Growth(4294967295u).grow().pieces.empty());
}

TEST(Tree, BranchesAreConnectedAndGetThinner) {
  for (unsigned seed = 1; seed <= 30; ++seed) {
    const Tree tree = Growth(seed).grow();
    int deepest = 0;
    for (size_t i = 0; i < tree.pieces.size(); ++i) {
      const Piece& piece = tree.pieces[i];
      if (i == 0) {
        EXPECT_EQ(piece.parent, -1);
        EXPECT_EQ(piece.from, vec3(0));
        continue;
      }
      ASSERT_GE(piece.parent, 0);
      ASSERT_LT(piece.parent, int(i));
      const Piece& parent = tree.pieces[size_t(piece.parent)];
      EXPECT_EQ(piece.from, parent.to);
      EXPECT_LE(piece.fromRadius, parent.toRadius * 1.0001f);
      EXPECT_LT(piece.toRadius, piece.fromRadius);
      EXPECT_GT(piece.to.y, 0) << "a branch grows into the ground";
      EXPECT_LE(piece.forks - parent.forks, 1);
      deepest = std::max(deepest, piece.forks);
    }
    EXPECT_EQ(deepest, 7);
    EXPECT_GT(tree.leaves.size(), 500u);
    std::set<float> moments;
    for (const Leaf& leaf : tree.leaves) moments.insert(leaf.moment);
    EXPECT_GT(moments.size(), tree.leaves.size() * 9 / 10);
  }
}

TEST(Tree, BarkFacesOutwards) {
  const Tree tree = Growth(3).grow();
  const kit::MeshData mesh = bark(tree);
  for (const kit::Vertex& vertex : mesh.vertices) ASSERT_NEAR(glm::length(vertex.normal), 1, 1e-3);
  // Triangles agree with their normals.
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    const kit::Vertex &a = mesh.vertices[mesh.indices[i]], &b = mesh.vertices[mesh.indices[i + 1]],
                      &c = mesh.vertices[mesh.indices[i + 2]];
    const vec3 area = glm::cross(b.position - a.position, c.position - a.position);
    if (glm::length(area) > 1e-9f) {
      ASSERT_GT(glm::dot(area, a.normal + b.normal + c.normal), 0);
    }
  }
}

// ---------------------------------------------------------------- lightning

TEST(Lightning, StrikesAboutOncePerSecond) {
  float last = -1;
  for (int number = 0; number < 200; ++number) {
    const float moment = strikeMoment(number, 1);
    EXPECT_EQ(moment, strikeMoment(number, 1));
    EXPECT_GE(moment, float(number));
    EXPECT_LT(moment, float(number) + 0.45f);
    EXPECT_GT(moment - last, 0.5f);
    last = moment;
  }
}

TEST(Lightning, PathIsConnectedAndHasBranches) {
  for (int number = 0; number < 50; ++number) {
    const std::vector<Spark> sparks = strike(number, 1);
    std::set<vec3, Less> ends;
    int branches = 0;
    for (const Spark& spark : sparks) {
      branches += spark.light < 1;
      EXPECT_GE(std::min(spark.from.y, spark.to.y), -0.3f);
      if (&spark != &sparks.front()) {
        EXPECT_TRUE(ends.count(spark.from)) << "a piece hangs in the air";
      }
      ends.insert(spark.to);
      ends.insert(spark.from);
    }
    EXPECT_GT(branches, 3);
    EXPECT_NEAR(sparks.front().from.y, 7.5f, 1e-4);
  }
}

// ---------------------------------------------------------------- cameras

TEST(Turntable, StaysBetweenItsLimits) {
  Turntable table(vec3(0, 1, 0));
  table.lookFrom({5, 4, 6});
  EXPECT_NEAR(glm::distance(table.eye(), vec3(5, 4, 6)), 0, 1e-4);
  table.drag({0.3f, -100});  // a very fast movement
  EXPECT_NEAR(glm::degrees(std::asin((table.eye().y - 1) / glm::distance(table.eye(), table.centre()))), 89, 0.05);
  table.drag({-7, 100});
  EXPECT_NEAR(glm::degrees(std::asin((table.eye().y - 1) / glm::distance(table.eye(), table.centre()))), -89, 0.05);
  table.wheel(1000);
  EXPECT_NEAR(glm::distance(table.eye(), table.centre()), Turntable::kNearest, 1e-3);
  table.wheel(-1000);
  EXPECT_NEAR(glm::distance(table.eye(), table.centre()), Turntable::kFarthest, 1e-3);
}

TEST(Turntable, OneHeightOfTheWindowIsHalfATurn) {
  Turntable table(vec3(0));
  table.lookFrom({0, 0, 8});
  table.drag({1, 0});
  EXPECT_NEAR(glm::distance(table.eye(), vec3(0, 0, -8)), 0, 1e-4);
  table.drag({0.5f, 0});
  EXPECT_NEAR(std::abs(table.eye().x), 8, 1e-4);
}

TEST(Walker, EyeIsHalfAUnitAboveTheGround) {
  const kit::Noise noise(1);
  const kit::HeightGrid ground(64, 40, 1.5f, [&](float x, float z) { return 20 * noise.layers(x / 20, z / 20, 4); });
  Walker walker;
  kit::Camera camera;
  camera.look({{3, 50, 4}, {0, 40, 0}});
  walker.guide(camera, ground);
  EXPECT_EQ(camera.eye(), vec3(3, 50, 4));  // flying keeps the place
  walker.walking = true;
  kit::Random random(2);
  for (int i = 0; i < 2000; ++i) {
    camera.move({random.in(-4, 4), random.in(-2, 2), random.in(-4, 4)});
    walker.guide(camera, ground);
    const vec3 eye = camera.eye();
    ASSERT_NEAR(eye.y, ground.at(eye.x, eye.z) + 0.5f, 1e-4);
    ASSERT_LE(std::abs(eye.x), ground.halfSize().x - 2);
    ASSERT_LE(std::abs(eye.z), ground.halfSize().y - 2);
  }
  walker.walking = false;
  const vec3 before = camera.eye();
  walker.guide(camera, ground);
  EXPECT_EQ(camera.eye(), before);
}

TEST(Camera, LooksWhereItIsTold) {
  kit::Camera camera;
  for (const vec3 target : {vec3(1, 2, 3), vec3(-4, 0, 0), vec3(0, 0, -9), vec3(2, -7, 1)}) {
    camera.look({{0.5f, 1, 2}, target});
    const vec3 wanted = glm::normalize(target - vec3(0.5f, 1, 2));
    EXPECT_GT(glm::dot(camera.forward(), wanted), 0.99999f);
    const glm::vec4 seen = camera.viewFromWorld() * glm::vec4(target, 1);
    EXPECT_NEAR(seen.x, 0, 1e-4);
    EXPECT_NEAR(seen.y, 0, 1e-4);
    EXPECT_LT(seen.z, 0);
  }
  camera.look({{0, 0, 0}, {0, 5, 0}});  // straight up is cut to 89 degrees
  EXPECT_NEAR(camera.pitch(), 89, 1e-3);
}

TEST(Camera, NeverTipsOver) {
  kit::Camera camera;
  kit::CameraKeys keys;
  keys.press('I');
  keys.step(camera, 10);  // one step of ten seconds
  EXPECT_FLOAT_EQ(camera.pitch(), 89);
  keys.release('I');
  keys.press(kit::Down);
  for (int i = 0; i < 5000; ++i) keys.step(camera, 1.0 / 240);
  EXPECT_FLOAT_EQ(camera.pitch(), -89);
  EXPECT_GT(camera.viewFromWorld()[1][1], 0) << "the picture is upside down";
}

TEST(Camera, MovesAlongItsAxes) {
  auto moved = [](std::initializer_list<kit::Key> held, double seconds, int steps) {
    kit::Camera camera;
    camera.look({{0, 0, 0}, {0, 0, -1}});
    camera.speed = 2;
    kit::CameraKeys keys;
    for (const kit::Key key : held) keys.press(key);
    for (int i = 0; i < steps; ++i) keys.step(camera, seconds / steps);
    return camera.eye();
  };
  auto near = [](vec3 a, vec3 b) { return glm::distance(a, b) < 2e-3f; };
  EXPECT_TRUE(near(moved({'W'}, 3, 90), vec3(0, 0, -6)));
  EXPECT_TRUE(near(moved({'S'}, 3, 180), vec3(0, 0, 6)));
  EXPECT_TRUE(near(moved({'D'}, 3, 432), vec3(6, 0, 0)));
  EXPECT_TRUE(near(moved({'A'}, 3, 1), vec3(-6, 0, 0)));
  EXPECT_TRUE(near(moved({kit::PageUp}, 1, 7), vec3(0, 2, 0)));
  EXPECT_TRUE(near(moved({'W', 'S'}, 1, 7), vec3(0)));
  EXPECT_TRUE(near(moved({'W', kit::Shift}, 1, 7), vec3(0, 0, -10)));
  EXPECT_NEAR(glm::length(moved({'W', 'D'}, 1, 30)), 2, 1e-3) << "the diagonal is not faster";
  // A curve ends at nearly the same place, whatever the length of the steps is.
  EXPECT_LT(glm::distance(moved({'W', 'L'}, 2, 60), moved({'W', 'L'}, 2, 2 * 144)), 0.06f);
  EXPECT_LT(glm::distance(moved({'W', 'L'}, 2, 2 * 240), moved({'W', 'L'}, 2, 2 * 144)), 0.01f);
}

TEST(Camera, OrbitKeepsTheTarget) {
  kit::Camera camera;
  camera.kind = kit::Camera::Kind::Orbit;
  camera.look({{0, 3, 6}, {0, 1, 0}});
  const float distance = glm::distance(vec3(0, 3, 6), vec3(0, 1, 0));
  kit::CameraKeys keys;
  keys.press(kit::Right);
  for (int i = 0; i < 240; ++i) keys.step(camera, 1.0 / 240);
  EXPECT_GT(camera.eye().x, 1);  // the camera goes to the side of the key
  EXPECT_NEAR(glm::distance(camera.view().target, vec3(0, 1, 0)), 0, 1e-3);
  EXPECT_NEAR(glm::distance(camera.eye(), vec3(0, 1, 0)), distance, 1e-3);
  camera.zoom(1e6f);
  EXPECT_NEAR(glm::distance(camera.eye(), vec3(0, 1, 0)), camera.leastDistance, 1e-3);
}

TEST(Camera, NothingIsCutOffInAHighPicture) {
  kit::Camera camera;
  const glm::vec4 side = camera.clipFromView(0.25f) * glm::vec4(1, 0, -5, 1);
  const glm::vec4 top = camera.clipFromView(4) * glm::vec4(0, 1, -5, 1);
  EXPECT_NEAR(side.x / side.w, top.y / top.w, 1e-5);
}

// ---------------------------------------------------------------- keys

TEST(Controls, ChoiceSwitchAndToggle) {
  kit::Controls controls;
  int filter = 1;
  bool moves = true, flat = false;
  controls.choice(filter, "Filter", {{'E', "none"}, {'R', "raw"}, {'T', "smooth"}});
  controls.onOff(moves, "Lamp", {'V', "moves"}, {'B', "stands"});
  controls.toggle(flat, "Shape", 'F', "flat", "round");
  EXPECT_EQ(controls.status(), "raw, moves, round");
  EXPECT_TRUE(controls.press('T'));
  EXPECT_TRUE(controls.press('B'));
  EXPECT_TRUE(controls.press('F'));
  EXPECT_FALSE(controls.press('Q'));
  EXPECT_EQ(filter, 2);
  EXPECT_EQ(controls.status(), "smooth, stands, flat");
  controls.press('F');
  EXPECT_FALSE(flat);
  EXPECT_NE(controls.list().find("  T         smooth (at the start)"), std::string::npos);
}

TEST(Controls, DialKeepsItsLimitsAtEverySpeed) {
  auto held = [](double seconds, int perSecond) {
    kit::Controls controls;
    float amount = 0.5f;
    controls.dial(amount, "Clouds", {'N', "fewer"}, {'M', "more"}, {0, 1, 0.1f}, [] { return std::string("x"); });
    controls.press('N');
    for (int i = 0; i < int(seconds * perSecond); ++i) controls.step(1.0 / perSecond);
    controls.release('N');
    for (int i = 0; i < perSecond; ++i) controls.step(1.0 / perSecond);
    return amount;
  };
  EXPECT_NEAR(held(0.1, 60), 0.4, 1e-6);  // a short press is one step
  EXPECT_NEAR(held(0.45, 240), 0.2, 1e-6);
  for (const int perSecond : {30, 60, 144}) EXPECT_NEAR(held(0.45, perSecond), 0.2, 1e-6) << perSecond;
  EXPECT_EQ(held(20, 60), 0);
}

TEST(Controls, ModeText) {
  kit::Controls controls;
  int a = 0;
  float b = 0;
  controls.choice(a, "A", {{'C', "c"}, {'5', "five"}});
  controls.dial(b, "B", {'-', "less"}, {'+', "more"}, {0, 1, 1}, [] { return std::string(); });
  EXPECT_EQ(controls.parseMode("c 5"), (std::vector<kit::Key>{'C', '5'}));
  EXPECT_EQ(controls.parseMode("+-C"), (std::vector<kit::Key>{'+', '-', 'C'}));
  EXPECT_EQ(controls.parseMode("  Space  C "), (std::vector<kit::Key>{kit::Space, 'C'}));
  EXPECT_TRUE(controls.parseMode("").empty());
  EXPECT_THROW(controls.parseMode("CX"), kit::UsageError);
  EXPECT_THROW(controls.parseMode("\xc3\xa4"), kit::UsageError);
}

// ---------------------------------------------------------------- command line

kit::Settings parsed(std::vector<std::string> arguments) { return kit::CommandLine().parse(arguments); }

TEST(CommandLine, EveryOptionWithItsLimits) {
  EXPECT_EQ(*parsed({"--size", "16x16"}).size, glm::ivec2(16));
  EXPECT_EQ(*parsed({"--size", "8192x8192"}).size, glm::ivec2(8192));
  EXPECT_EQ(*parsed({"--size=640x480"}).size, glm::ivec2(640, 480));
  EXPECT_EQ(parsed({"--seed", "0"}).seed, 0u);
  EXPECT_EQ(parsed({"--seed", "4294967295"}).seed, 4294967295u);
  for (const int samples : {0, 2, 4, 8}) EXPECT_EQ(*parsed({"--samples", std::to_string(samples)}).samples, samples);
  EXPECT_EQ(*parsed({"--time", "0"}).time, 0);
  EXPECT_EQ(*parsed({"--time", "3600"}).time, 3600);
  EXPECT_EQ(*parsed({"--time", "2.5"}).time, 2.5);
  EXPECT_EQ(*parsed({"--frames", "1"}).frames, 1);
  EXPECT_TRUE(parsed({"--fullscreen"}).fullscreen);
  EXPECT_FALSE(parsed({"--no-vsync"}).vsync);
  EXPECT_TRUE(parsed({}).vsync);
  EXPECT_EQ(parsed({"--mode", "C", "--mode", "M"}).mode, "C M");
  const kit::View view = *parsed({"--camera", "1,2,3,-4,5.5,1e2"}).view;
  EXPECT_EQ(view.eye, vec3(1, 2, 3));
  EXPECT_EQ(view.target, vec3(-4, 5.5f, 100));
  EXPECT_EQ(parsed({"--render", "a=b.png"}).render, "a=b.png");
  EXPECT_EQ(parsed({"--render", "-"}).render, "-");
}

TEST(CommandLine, WrongUse) {
  const std::vector<std::vector<std::string>> wrong = {
      {"--size", "15x16"}, {"--size", "16x8193"}, {"--size", "x"}, {"--size", "10"}, {"--size", "100x"}, {"--size", "100x100x100"},
      {"--size", "-100x100"}, {"--size", " 100x100"}, {"--size", "99999999999999999999x100"}, {"--size"}, {"--size", ""},
      {"--samples", "3"}, {"--samples", "16"}, {"--samples", "-1"}, {"--samples", ""},
      {"--seed", "-1"}, {"--seed", "4294967296"}, {"--seed", "1.5"}, {"--seed", "x"}, {"--seed"},
      {"--time", "-1"}, {"--time", "nan"}, {"--time", "inf"}, {"--time", "3601"}, {"--time", "1s"}, {"--time"},
      {"--frames", "0"}, {"--frames", "-5"}, {"--frames", "1e3"}, {"--frames"},
      {"--camera", "1,2,3"}, {"--camera", "1,2,3,4,5,6,7"}, {"--camera", "1,2,3,4,5,"}, {"--camera", "a,b,c,d,e,f"},
      {"--camera", "1,2,3,1,2,3"}, {"--camera", "nan,0,0,0,0,0"}, {"--camera"},
      {"--render", ""}, {"--render"}, {"--mode"}, {"--shaders", ""}, {"--shaders"},
      {"--fullscreen=1"}, {"--help=yes"}, {"--colour"}, {"-h"}, {"file"}, {""}, {"--"},
      {"--render", "a.png", "--frames", "3"}, {"--render", "a.png", "--fullscreen"}};
  for (const auto& arguments : wrong) {
    std::string all;
    for (const std::string& argument : arguments) all += "'" + argument + "' ";
    EXPECT_THROW(parsed(arguments), kit::UsageError) << all;
  }
}

TEST(CommandLine, OwnOptions) {
  kit::CommandLine line;
  int blades = 10;
  line.add("--blades", "N", "number of blades", blades, 1, 50);
  EXPECT_NE(line.help("grass", "x").find("number of blades, 1 to 50 (default 10)"), std::string::npos);
  EXPECT_THROW(line.parse({"--blades", "0"}), kit::UsageError);
  EXPECT_THROW(line.parse({"--blades", "51"}), kit::UsageError);
  line.parse({"--blades", "50"});
  EXPECT_EQ(blades, 50);
}

// ---------------------------------------------------------------- pictures

std::vector<uint8_t> bytesOf(const std::string& text) { return {text.begin(), text.end()}; }

kit::Image someImage(int width, int height) {
  kit::Image image(width, height);
  kit::Random random(uint64_t(width) * 1000 + uint64_t(height));
  for (uint8_t& value : image.rgba) value = uint8_t(random.below(256));
  return image;
}

struct Images : testing::Test {
  void SetUp() override {
    folder = std::filesystem::temp_directory_path() / ("gl_images_" + std::to_string(::getpid()));
    std::filesystem::create_directories(folder);
  }
  void TearDown() override { std::filesystem::remove_all(folder); }
  std::filesystem::path folder;
};

TEST_F(Images, PngKeepsEveryPixel) {
  for (const auto& [width, height] : {std::pair{1, 1}, {3, 5}, {17, 2}, {640, 3}}) {
    const kit::Image image = someImage(width, height);
    const kit::Image back = kit::decodeImage(kit::encodePng(image), "x");
    EXPECT_EQ(back.width, width);
    EXPECT_EQ(back.height, height);
    EXPECT_EQ(back.rgba, image.rgba);
  }
}

TEST_F(Images, PpmKeepsTheColours) {
  const kit::Image image = someImage(7, 4), back = kit::decodeImage(kit::encodePpm(image), "x");
  ASSERT_EQ(back.width, 7);
  for (int y = 0; y < 4; ++y)
    for (int x = 0; x < 7; ++x) {
      for (int i = 0; i < 3; ++i) EXPECT_EQ(back.at(x, y)[i], image.at(x, y)[i]);
      EXPECT_EQ(back.at(x, y)[3], 255);
    }
}

TEST_F(Images, OtherKindsOfPpm) {
  const kit::Image text = kit::decodeImage(bytesOf("P3 # comment\n2 1\n# another\n15\n0 15 5  15 0 0\n"), "x");
  EXPECT_EQ(text.rgba, (std::vector<uint8_t>{0, 255, 85, 255, 255, 0, 0, 255}));
  const kit::Image wide = kit::decodeImage(bytesOf(std::string("P6 1 1 65535\n\xff\xff\x80\x00\x00\x00", 19)), "x");
  EXPECT_EQ(wide.rgba, (std::vector<uint8_t>{255, 128, 0, 255}));
}

TEST_F(Images, BrokenFilesAreRefused) {
  const std::string png = [] {
    const auto bytes = kit::encodePng(someImage(9, 9));
    return std::string(bytes.begin(), bytes.end());
  }();
  std::vector<std::string> broken = {"", "P", "P6", "P6 ", "P6 2 2 255\n12", "P6 0 2 255\n", "P6 -1 2 255\n", "P6 99999999 99999999 255\n",
                                     "P6 60000 60000 255\nabc", "P6 2 2 0\n", "P6 2 2 70000\n", "P3 1 1 255 1 2", "P3 1 1 255 1 2 300",
                                     "P6 1 1 15\n\x10\x10\x10", "P5 1 1 255\n1", "GIF89a", "\x89PNG", "\x89PNG\r\n\x1a\n", png.substr(0, 40),
                                     png.substr(0, png.size() / 2)};
  // A header that promises a gigantic picture.
  std::string large = png;
  large[16] = 0x3f;
  large[20] = 0x3f;
  broken.push_back(large);
  for (const std::string& text : broken) EXPECT_THROW(kit::decodeImage(bytesOf(text), "x"), kit::Error) << text.substr(0, 30);
  // Damaged at one place: a message or a picture, never anything worse.
  for (size_t i = 0; i < png.size(); ++i) {
    std::string damaged = png;
    damaged[i] = char(damaged[i] ^ 0x55);
    try {
      kit::decodeImage(bytesOf(damaged), "x");
    } catch (const kit::Error&) {
    }
  }
}

TEST_F(Images, FilesAppearOnlyWhenComplete) {
  const std::string path = folder / "a.png";
  std::ofstream(path) << "old";
  kit::writeImage(someImage(5, 5), path);
  EXPECT_EQ(kit::readImage(path).width, 5);
  kit::writeImage(someImage(6, 5), folder / "b.ppm");
  std::ifstream ppm(folder / "b.ppm");
  std::string magic;
  ppm >> magic;
  EXPECT_EQ(magic, "P6");
  int files = 0;
  for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) ++files;
  EXPECT_EQ(files, 2) << "a temporary file was left";
}

TEST_F(Images, LinksAndDevicesStay) {
  std::ofstream(folder / "real.png") << "old";
  std::filesystem::create_symlink(folder / "real.png", folder / "link.png");
  kit::writeImage(someImage(3, 3), folder / "link.png");
  EXPECT_TRUE(std::filesystem::is_symlink(folder / "link.png"));
  EXPECT_EQ(kit::readImage(folder / "real.png").width, 3);
  EXPECT_NO_THROW(kit::writeImage(someImage(3, 3), "/dev/null"));
  EXPECT_TRUE(std::filesystem::is_character_file("/dev/null"));
}

TEST_F(Images, WritingCanFail) {
  EXPECT_THROW(kit::writeImage(someImage(3, 3), folder / "no" / "a.png"), kit::Error);
  EXPECT_THROW(kit::writeImage(someImage(3, 3), folder), kit::Error);
  EXPECT_THROW(kit::writeImage(someImage(300, 300), "/dev/full"), kit::Error);
  EXPECT_THROW(kit::readImage(folder / "missing.png"), kit::Error);
  EXPECT_THROW(kit::readImage(folder), kit::Error);
}

TEST_F(Images, FlippedTwiceIsTheSame) {
  const kit::Image image = someImage(5, 3), upsideDown = kit::flipped(image);
  EXPECT_EQ(upsideDown.at(2, 0)[1], image.at(2, 2)[1]);
  EXPECT_EQ(kit::flipped(upsideDown).rgba, image.rgba);
}

TEST(Strokes, SeveralBlanksStartAColumn) {
  const float width = kit::textSize(20, "  F1        list").x;
  for (const char* line : {"  Home      list", "  W S A D   list", "  1         list"}) EXPECT_EQ(kit::textSize(20, line).x, width) << line;
  EXPECT_LT(kit::textSize(20, "  1 list").x, kit::textSize(20, "  W list").x);  // one blank is just a blank
}

TEST(Strokes, LettersStayInsideTheirSize) {
  std::string all;
  for (char c = 32; c < 127; ++c) {
    all += c;
    if (c % 16 == 15) all += '\n';
  }
  all += "\xc3\xa4\t";  // unknown signs become a box
  const float height = 20;
  const vec2 size = kit::textSize(height, all);
  kit::Image image(int(size.x) + 20, int(size.y) + 20);
  kit::drawText(image, {10, 10}, height, all, {255, 255, 255, 255});
  size_t ink = 0;
  for (int y = 0; y < image.height; ++y)
    for (int x = 0; x < image.width; ++x) {
      const bool set = image.at(x, y)[0] > 0;
      ink += set;
      if (x < 5 || y < 5 || x >= image.width - 5) {
        ASSERT_FALSE(set) << x << " " << y;
      }
    }
  EXPECT_GT(ink, 1000u);
}

TEST(Strokes, DrawingOutsideThePictureIsHarmless) {
  kit::Image image(8, 8);
  kit::drawText(image, {-100, -50}, 60, "Hello\nWorld", {255, 0, 0, 255});
  kit::drawText(image, {1000, 1000}, 60, "Hello", {255, 0, 0, 255});
  kit::drawStroke(image, {-1e6f, 4}, {1e6f, 4}, 2, {9, 9, 9, 255});
  EXPECT_EQ(image.at(4, 4)[0], 9);
  kit::Image one(1, 1);
  kit::drawStroke(one, {0.5f, 0.5f}, {0.5f, 0.5f}, 1, {200, 0, 0, 255});
  EXPECT_EQ(one.at(0, 0)[0], 200);
}

TEST(Strokes, EveryLetterAndDigitIsDifferent) {
  std::set<std::vector<uint8_t>> pictures;
  const std::string signs = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:;!?-+=_/|()[]<>*%'\"#&~^\\";
  for (const char c : signs) {
    kit::Image image(40, 40);
    kit::drawText(image, {8, 8}, 21, std::string(1, c), {255, 255, 255, 255});
    pictures.insert(image.rgba);
  }
  EXPECT_EQ(pictures.size(), signs.size());
}

}  // namespace
