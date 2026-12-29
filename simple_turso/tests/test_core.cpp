// Mathematics, scene tree, rays, culling, animation, threads and the planning of pictures.
#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <ctime>
#include <map>
#include <set>

#include "controls.h"
#include "lanthorn/builtin.h"
#include "lanthorn/frame.h"
#include "lanthorn/mesh.h"
#include "lanthorn/pool.h"

using namespace lanthorn;

namespace {

ObjectId box_at(Scene& scene, const Vec3& position, const Vec3& size = {2, 2, 2}, ObjectId parent = {}) {
  MeshId mesh = scene.find_mesh("box");
  if (!mesh) {
    Shape shape;
    shape.size = {2, 2, 2};
    mesh = scene.add_shape("box", shape);
  }
  const ObjectId id = scene.add_model("b", {mesh, {}, true, 0, 0.2F}, parent);
  scene.set_position(id, position);
  scene.set_scale(id, size * 0.5F);
  return id;
}

TEST(Math, RotationsAndProjection) {
  const Vec3 v = Quat::angles(90, 0) * Vec3{0, 0, 1};
  EXPECT_NEAR(v.x, 1, 1e-6);
  EXPECT_LT((Quat::angles(0, 90) * Vec3{0, 0, 1}).y, -0.999F);
  const Vec4 near = perspective(90, 1, 1, 10) * Vec4{0, 0, 1, 1};
  const Vec4 far = perspective(90, 1, 1, 10) * Vec4{0, 0, 10, 1};
  EXPECT_NEAR(near.z / near.w, -1, 1e-5);
  EXPECT_NEAR(far.z / far.w, 1, 1e-5);
}

TEST(Shapes, TrianglesFaceOutwards) {
  for (const std::string& kind : shape_kinds()) {
    if (kind == "plant" || kind == "figure" || kind == "plane" || kind == "torus") continue;
    Shape shape;
    shape.kind = kind;
    const Mesh mesh = make_shape(shape);
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
      const Vec3 a = mesh.vertices[mesh.indices[i]].position, b = mesh.vertices[mesh.indices[i + 1]].position, c = mesh.vertices[mesh.indices[i + 2]].position;
      EXPECT_GE(dot(cross(b - a, c - a), (a + b + c) * (1.0F / 3)), -1e-6F) << kind;
    }
  }
}

TEST(Rays, ExampleOfABox) {
  Scene scene;
  box_at(scene, {});
  const auto hit = scene.nearest({{0, 0, -5}, {0, 0, 1}});
  ASSERT_TRUE(hit);
  EXPECT_NEAR(hit->distance, 4, 1e-5);
  EXPECT_NEAR(hit->normal.z, -1, 1e-5);
  EXPECT_FALSE(scene.nearest({{0, 0, -5}, {0, 0, -1}}));
  // From inside the far side is hit.
  EXPECT_NEAR(scene.nearest({{0, 0, 0}, {0, 0, 1}})->distance, 1, 1e-5);
  EXPECT_THROW(scene.nearest({{0, 0, 0}, {0, 0, 0}}), Error);
}

TEST(Rays, TinyTrianglesAndScaledNormals) {
  float distance = 0;
  EXPECT_TRUE(hit_triangle({{0.00002F, 0.00002F, -1}, {0, 0, 1}}, {0, 0, 0}, {0, 0.0001F, 0}, {0.0001F, 0, 0}, 10, &distance));
  EXPECT_NEAR(distance, 1, 1e-6);
  Scene scene;
  Shape shape;
  shape.kind = "sphere";
  const MeshId mesh = scene.add_shape("s", shape);
  const ObjectId parent = scene.add_group("g");
  scene.set_scale(parent, {1, 4, 1});
  const ObjectId id = scene.add_model("s", {mesh, {}, true, 0, 0.2F}, parent);
  scene.set_rotation(id, Quat::angles(30, 20, 10));
  const Ray ray{{0.1F, 0.2F, -9}, {0, 0, 1}};
  const auto hit = scene.nearest(ray);
  ASSERT_TRUE(hit);
  // Independent: the triangle that is hit, transformed corner by corner.
  const Mesh& m = *scene.mesh(mesh).mesh;
  const Affine world = scene.world(id);
  float best = 1e9F;
  Vec3 normal;
  for (std::size_t i = 0; i < m.indices.size(); i += 3) {
    const Vec3 a = world.point(m.vertices[m.indices[i]].position), b = world.point(m.vertices[m.indices[i + 1]].position), c = world.point(m.vertices[m.indices[i + 2]].position);
    float d = 0;
    if (hit_triangle(ray, a, b, c, best, &d)) best = d, normal = normalize(cross(b - a, c - a));
  }
  EXPECT_NEAR(hit->distance, best, 1e-4);
  EXPECT_LT(degrees(std::acos(clamp(dot(hit->normal, normal), -1, 1))), 0.05F);
}

TEST(Scene, TreeAndHandles) {
  Scene scene;
  const ObjectId a = scene.add_group("a"), b = scene.add_group("b", a);
  const ObjectId box = box_at(scene, {1, 0, 0}, {2, 2, 2}, b);
  scene.set_position(a, {0, 5, 0});
  EXPECT_EQ(scene.world(box).origin, (Vec3{1, 5, 0}));
  EXPECT_THROW(scene.set_parent(a, b), Error);
  EXPECT_THROW(scene.set_parent(a, a), Error);
  EXPECT_THROW(scene.set_position(a, {NAN, 0, 0}), Error);
  scene.set_parent(box, {}, Keep::world);
  EXPECT_EQ(scene.world(box).origin, (Vec3{1, 5, 0}));
  scene.remove(box);
  const ObjectId other = box_at(scene, {});
  EXPECT_FALSE(scene.exists(box));
  EXPECT_NE(box, other);
  EXPECT_THROW(scene.set_position(box, {}), Error);
  scene.set_scale(other, {0, 0, 0});
  EXPECT_FALSE(scene.nearest({{0, 0, -5}, {0, 0, 1}}));
}

TEST(Scene, QueriesMatchATestOfEveryObject) {
  Scene scene;
  Random random(5);
  std::vector<ObjectId> all;
  for (int i = 0; i < 600; ++i) {
    const float x = random.between(-80, 80), y = random.between(-80, 80), z = random.between(-80, 80);
    all.push_back(box_at(scene, {x, y, z}));
  }
  all.push_back(box_at(scene, {1e6F, 0, 0}));
  for (int round = 0; round < 100; ++round) {
    for (int i = 0; i < 100; ++i) scene.set_position(all[random.below(600)], random.direction() * random.between(0, 300));
    const ViewVolume volume(perspective(50, 1.5F, 0.5F, 120));
    std::vector<ObjectId> expected;
    for (const ObjectId id : all) {
      if (volume.may_see(scene.box(id))) expected.push_back(id);
    }
    EXPECT_EQ(scene.seen(volume).size(), expected.size());
    const Ray ray{{-100, 1, 2}, {1, 0.01F, 0}};
    std::size_t hits = 0;
    for (const ObjectId id : all) hits += may_hit(ray, scene.box(id), 1e30F) && scene.box(id).high.x > -100 ? 1U : 0U;
    EXPECT_LE(scene.hits(ray).size(), hits);
  }
  EXPECT_TRUE(scene.nearest({{1e6F - 10, 0, 0}, {1, 0, 0}}));
}

TEST(Animation, KeysOfTheExample) {
  Track track;
  track.positions = {{0.8F, {0, 0, 0}}, {1.0F, {10, 0, 0}}};
  const float expected[][2] = {{0, 0}, {0.4F, 0}, {0.9F, 5}, {1, 10}};
  for (const auto& e : expected) {
    Placement p;
    sample(track, e[0], 1, false, &p);
    EXPECT_NEAR(p.position.x, e[1], 1e-4) << e[0];
  }
  EXPECT_NEAR(time_inside(-0.25, 1, true), 0.75F, 1e-6);
  EXPECT_EQ(time_inside(1e12, 1, false), 1);
  EXPECT_EQ(time_inside(5, 0, true), 0);
}

TEST(Animation, WalkingFeetStayOnTheFloor) {
  Scene scene;
  Shape shape;
  shape.kind = "figure";
  shape.size = {0.66F, 1.8F, 0.4F};
  const MeshId mesh = scene.add_shape("f", shape);
  EXPECT_GE(scene.mesh(mesh).mesh->bones.size(), 15U);
  const ObjectId id = scene.add_model("f", {mesh, {}, true, 0, 0.2F});
  scene.set_position(id, {0, 0.9F, 0});
  const AnimationId walk = scene.add_animation("walk", std::make_shared<const Animation>(make_movement("walk")));
  Player player;
  player.animation = walk;
  scene.set_players(id, {player});
  for (int i = 0; i < 40; ++i) {
    scene.advance(0.025);
    scene.settle();
    const std::vector<Affine>& pose = scene.pose(id);
    const Mesh& m = *scene.mesh(mesh).mesh;
    float lowest = 100;
    for (const Vertex& v : m.vertices) {
      Vec3 p;
      for (int k = 0; k < 4; ++k) {
        if (v.weights[static_cast<std::size_t>(k)] != 0) p += pose[v.bones[static_cast<std::size_t>(k)]].point(v.position) * (static_cast<float>(v.weights[static_cast<std::size_t>(k)]) / 65535);
      }
      lowest = std::min(lowest, scene.world(id).point(p).y);
    }
    EXPECT_GT(lowest, -0.05F) << i;
  }
}

TEST(Threads, PoolRunsEveryNumberOnceAndPassesExceptions) {
  for (int round = 0; round < 300; ++round) {
    Pool pool(4);
    if (round % 2 == 0) continue;
    std::atomic<int> sum{0};
    pool.each(1000, 7, [&](std::size_t a, std::size_t b) {
      for (std::size_t i = a; i < b; ++i) sum += static_cast<int>(i);
    });
    EXPECT_EQ(sum, 499500);
  }
  Pool pool(3);
  EXPECT_THROW(pool.each(100, 1, [](std::size_t a, std::size_t) { if (a == 50) throw Error("x"); }), Error);
}

TEST(Frame, ResultsDoNotDependOnThreads) {
  Scene one = make_builtin("crowd", 60), four = make_builtin("crowd", 60);
  Pool pool(4);
  four.use(&pool);
  one.advance(3.7);
  four.advance(3.7);
  const Frame a = plan_frame(one, one.view(), {}, nullptr), b = plan_frame(four, four.view(), {}, nullptr, &pool);
  ASSERT_EQ(a.items.size(), b.items.size());
  EXPECT_GT(a.items.size(), 5U);
  ASSERT_EQ(a.faces.size(), b.faces.size());
  for (std::size_t i = 0; i < a.faces.size(); ++i) EXPECT_EQ(a.faces[i].signature, b.faces[i].signature);
}

Scene lamps(int count) {
  Scene scene;
  const ObjectId camera = scene.add_camera("c", {});
  scene.set_position(camera, {0, 0, -30});
  scene.set_view(camera);
  for (int i = 0; i < count; ++i) {
    Light light;
    light.shadows = true;
    light.range = 5;
    const ObjectId id = scene.add_light("l", light);
    scene.set_position(id, {static_cast<float>(i % 20) - 10, static_cast<float>(i / 20) * 0.1F, 0});
  }
  return scene;
}

TEST(Frame, ManyLightsAreAllKeptAndShadowMapsDoNotOverlap) {
  const Scene scene = lamps(300);
  ShadowCache cache;
  const Frame frame = plan_frame(scene, scene.view(), {640, 360, Shadows::normal, 4096}, &cache);
  EXPECT_EQ(frame.lights.size(), 300U);
  EXPECT_EQ(frame.dropped_lights, 0U);
  // 300 point lights need 1800 faces; the smallest size leaves room for 4096.
  EXPECT_EQ(frame.faces.size(), 1800U);
  std::vector<int> used(64 * 64, 0);
  for (const ShadowFace& face : frame.faces) {
    for (int y = face.y / 64; y < (face.y + face.size) / 64; ++y) {
      for (int x = face.x / 64; x < (face.x + face.size) / 64; ++x) EXPECT_EQ(used[static_cast<std::size_t>(y * 64 + x)]++, 0);
    }
  }
  const Frame again = plan_frame(scene, scene.view(), {640, 360, Shadows::normal, 4096}, &cache);
  for (const ShadowFace& face : again.faces) EXPECT_FALSE(face.redraw);
  const Frame small = plan_frame(scene, scene.view(), {640, 360, Shadows::normal, 1024}, nullptr);
  EXPECT_GT(small.dropped_shadows, 0U);
  EXPECT_EQ(small.lights.size(), 300U);
  EXPECT_THROW(plan_frame(scene, scene.view(), {0, 10, Shadows::off, 4096}, nullptr), Error);
}

TEST(Frame, EveryLightIsInTheTilesItCanReach) {
  const Scene scene = lamps(100);
  const Frame frame = plan_frame(scene, scene.view(), {320, 180, Shadows::off, 4096}, nullptr);
  Random random(9);
  for (int i = 0; i < 2000; ++i) {
    const std::uint32_t l = random.below(100);
    const Vec3 p = frame.lights[l].position + random.direction() * random.between(0, 4.99F);
    const Vec4 clip = frame.view_projection * Vec4{p.x, p.y, p.z, 1};
    if (clip.w <= 0 || std::fabs(clip.x) >= clip.w || std::fabs(clip.y) >= clip.w) continue;
    const int x = static_cast<int>((clip.x / clip.w * 0.5F + 0.5F) * 320) / frame.tile, y = static_cast<int>((clip.y / clip.w * 0.5F + 0.5F) * 180) / frame.tile;
    const std::size_t tile = static_cast<std::size_t>(y * frame.columns + x);
    const auto begin = frame.tile_lights.begin() + frame.tiles[tile * 2];
    EXPECT_NE(std::find(begin, begin + frame.tiles[tile * 2 + 1], l), begin + frame.tiles[tile * 2 + 1]);
  }
}

TEST(Builtin, CountsSeedsAndLimits) {
  EXPECT_EQ(make_builtin("boxes", 0).size(), 2U);
  const Scene a = make_builtin("rooms", 50, 3), b = make_builtin("rooms", 50, 3);
  EXPECT_EQ(a.box().low, b.box().low);
  std::size_t lights = 0;
  std::vector<Vec3> points;
  for (const ObjectId id : a.all()) {
    if (a.type(id) != ObjectType::light) continue;
    ++lights;
    if (a.light(id).kind == Light::Kind::point) points.push_back(a.world(id).origin);
  }
  EXPECT_GT(lights, 100U);
  ASSERT_EQ(points.size(), 100U);
  for (std::size_t i = 0; i < points.size(); ++i) {
    for (std::size_t j = i + 1; j < points.size(); ++j) EXPECT_GE(length(points[i] - points[j]), 59.9F);
  }
  EXPECT_THROW(make_builtin("rooms", 1000001), Error);
  EXPECT_THROW(make_builtin("palace"), Error);
}

TEST(Builtin, MemoryDoesNotGrowOverManyFrames) {
  Scene scene = make_builtin("crowd", 40);
  ShadowCache cache;
  std::size_t before = 0;
  for (int i = 1; i <= 10000; ++i) {
    scene.advance(0.016);
    scene.settle();
    if (i % 100 == 0) plan_frame(scene, scene.view(), {}, &cache);
    if (i == 1000) before = scene.memory();
  }
  EXPECT_LT(scene.memory(), before + (1U << 20U));
  const Scene boxes = make_builtin("boxes", 1000);
  EXPECT_LT(boxes.memory() / boxes.size(), 1024U);
}

TEST(Controls, DiagonalPausesAndLimits) {
  app::Walk walk;
  walk.move(1, 1, 0, false, 0.05F, {});
  EXPECT_NEAR(length(walk.position), 0.25F, 1e-5);
  walk.position = {};
  walk.move(1, 0, 0, true, 30, {});
  EXPECT_NEAR(walk.position.z, 5, 1e-4);
  walk.look(0, 10000);
  EXPECT_EQ(walk.pitch, 90);
  walk.move(1, 0, 0, false, 0.1F, {{-1, 1, -1}, {1, 2, 1}});
  EXPECT_EQ(walk.position.y, 1);
}

}  // namespace

namespace {

// Ray against triangle in double precision (Moeller and Trumbore). `inside` is how far from the nearest edge the ray passes.
bool meets(const double* o, const double* d, const Vec3& a, const Vec3& b, const Vec3& c, double* t, double* inside) {
  const auto sub = [](const Vec3& p, const Vec3& q, double* r) { r[0] = double{p.x} - q.x, r[1] = double{p.y} - q.y, r[2] = double{p.z} - q.z; };
  const auto cross3 = [](const double* p, const double* q, double* r) { r[0] = p[1] * q[2] - p[2] * q[1], r[1] = p[2] * q[0] - p[0] * q[2], r[2] = p[0] * q[1] - p[1] * q[0]; };
  const auto dot3 = [](const double* p, const double* q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
  double e1[3], e2[3], p[3], q[3];
  sub(b, a, e1), sub(c, a, e2);
  cross3(d, e2, p);
  const double det = dot3(e1, p);
  if (det == 0) return false;
  const double s[3] = {o[0] - a.x, o[1] - a.y, o[2] - a.z};
  const double u = dot3(s, p) / det;
  cross3(s, e1, q);
  const double v = dot3(d, q) / det;
  *t = dot3(e2, q) / det;
  *inside = std::min({u, v, 1 - u - v});
  return *inside >= 0 && *t >= 0;
}

float uniform(Random& random, float low, float high) { return random.between(low, high); }

// A scene of shapes with any turn and other scales per axis, also mirrored ones.
std::vector<ObjectId> scattered(Scene& scene, Random& random, int count) {
  std::vector<MeshId> meshes;
  for (const char* kind : {"box", "sphere", "cylinder", "torus", "cone"}) {
    Shape shape;
    shape.kind = kind;
    shape.detail = 9;
    meshes.push_back(scene.add_shape(kind, shape));
  }
  std::vector<ObjectId> result;
  for (int i = 0; i < count; ++i) {
    const ObjectId id = scene.add_model("m", {meshes[random.below(5)], {}, true, 0, 0.2F});
    scene.set_position(id, {uniform(random, -20, 20), uniform(random, -20, 20), uniform(random, -20, 20)});
    scene.set_rotation(id, Quat::angles(uniform(random, 0, 360), uniform(random, -90, 90), uniform(random, 0, 360)));
    scene.set_scale(id, {uniform(random, 0.2F, 5) * (random.below(4) == 0 ? -1.0F : 1.0F), uniform(random, 0.2F, 5), uniform(random, 0.2F, 5)});
    result.push_back(id);
  }
  return result;
}

TEST(Rays, MatchASearchOverAllTriangles) {
  Random random(11);
  Scene scene;
  const std::vector<ObjectId> ids = scattered(scene, random, 120);
  int found = 0;
  for (int r = 0; r < 400; ++r) {
    const Vec3 origin{uniform(random, -30, 30), uniform(random, -30, 30), uniform(random, -30, 30)};
    const Vec3 aim = scene.world(ids[random.below(static_cast<std::uint32_t>(ids.size()))]).origin +
                     Vec3{uniform(random, -1, 1), uniform(random, -1, 1), uniform(random, -1, 1)};
    const Vec3 direction = normalize(aim - origin, {0, 0, 1});
    const double o[3] = {origin.x, origin.y, origin.z}, d[3] = {direction.x, direction.y, direction.z};
    std::map<std::uint32_t, double> expected;
    std::set<std::uint32_t> on_edge;
    for (const ObjectId id : ids) {
      const Mesh& mesh = *scene.mesh(scene.model(id).mesh).mesh;
      const Affine world = scene.world(id);
      for (const Part& part : mesh.details[0].parts) {
        for (std::uint32_t i = part.first; i < part.first + part.count; i += 3) {
          Vec3 c[3];
          for (int k = 0; k < 3; ++k) c[k] = world.point(mesh.vertices[mesh.indices[i + static_cast<std::uint32_t>(k)]].position);
          double t = 0, inside = 0;
          const bool hit = meets(o, d, c[0], c[1], c[2], &t, &inside);
          if (std::fabs(inside) < 1e-3) on_edge.insert(id.place);
          if (!hit) continue;
          const auto at = expected.find(id.place);
          if (at == expected.end() || t < at->second) expected[id.place] = t;
        }
      }
    }
    const std::vector<Hit> hits = scene.hits({origin, direction});
    std::map<std::uint32_t, double> got;
    for (const Hit& hit : hits) got[hit.object.place] = hit.distance;
    for (const ObjectId id : ids) {
      if (on_edge.count(id.place) != 0) continue;
      ASSERT_EQ(expected.count(id.place), got.count(id.place)) << "ray " << r << " object " << id.place;
      if (got.count(id.place) != 0) {
        EXPECT_NEAR(got[id.place], expected[id.place], 2e-3) << "ray " << r;
      }
    }
    found += static_cast<int>(hits.size());
    const auto nearest = scene.nearest({origin, direction});
    ASSERT_EQ(nearest.has_value(), !hits.empty());
    if (nearest) {
      EXPECT_FLOAT_EQ(nearest->distance, hits.front().distance);
    }
  }
  EXPECT_GT(found, 300);
}

TEST(Culling, MatchesACheckOfAllCorners) {
  Random random(5);
  Scene scene;
  const std::vector<ObjectId> ids = scattered(scene, random, 400);
  int in = 0, out = 0;
  for (int view = 0; view < 100; ++view) {
    const Vec3 eye{uniform(random, -30, 30), uniform(random, -30, 30), uniform(random, -30, 30)};
    const Quat turn = Quat::angles(uniform(random, 0, 360), uniform(random, -90, 90));
    const Vec3 x = turn * Vec3{1, 0, 0}, y = turn * Vec3{0, 1, 0}, z = turn * Vec3{0, 0, 1};
    const Affine to_view{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}, {-dot(x, eye), -dot(y, eye), -dot(z, eye)}};
    const Mat4 projection = view % 4 == 0 ? parallel(12, 8, 1, 40) : perspective(uniform(random, 20, 110), 1.5F, 1, 40);
    const Mat4 matrix = projection * Mat4(to_view);
    const std::vector<ObjectId> seen = scene.seen(ViewVolume(matrix));
    std::set<std::uint32_t> listed;
    for (const ObjectId id : seen) listed.insert(id.place);
    for (const ObjectId id : ids) {
      const Box box = scene.box(id);
      int outside[6] = {};
      bool corner_inside = false;
      for (int c = 0; c < 8; ++c) {
        const Vec4 p = matrix * Vec4{(c & 1) != 0 ? box.high.x : box.low.x, (c & 2) != 0 ? box.high.y : box.low.y, (c & 4) != 0 ? box.high.z : box.low.z, 1};
        const float margins[6] = {p.w + p.x, p.w - p.x, p.w + p.y, p.w - p.y, p.w + p.z, p.w - p.z};
        bool inside = true;
        for (int k = 0; k < 6; ++k) {
          if (margins[k] < -1e-3F) ++outside[k];
          if (margins[k] < 1e-3F) inside = false;
        }
        corner_inside = corner_inside || inside;
      }
      const bool behind_one_plane = std::find(std::begin(outside), std::end(outside), 8) != std::end(outside);
      if (corner_inside) {
        EXPECT_EQ(listed.count(id.place), 1U) << "view " << view;
      }
      if (behind_one_plane) {
        EXPECT_EQ(listed.count(id.place), 0U) << "view " << view;
      }
      in += corner_inside ? 1 : 0;
      out += behind_one_plane ? 1 : 0;
    }
  }
  EXPECT_GT(in, 500);
  EXPECT_GT(out, 500);
}

std::shared_ptr<const Animation> stays_at(const std::string& target, const Vec3& place) {
  Animation animation{"a", 2, {Track{}}};
  animation.tracks[0].target = target;
  animation.tracks[0].positions.push_back({0, place});
  return std::make_shared<const Animation>(animation);
}

Player plays(AnimationId animation, float weight, int layer) {
  Player player;
  player.animation = animation;
  player.weight = weight;
  player.layer = layer;
  return player;
}

void expect_at(const Vec3& got, const Vec3& expected) {
  EXPECT_NEAR(got.x, expected.x, 1e-5);
  EXPECT_NEAR(got.y, expected.y, 1e-5);
  EXPECT_NEAR(got.z, expected.z, 1e-5);
}

TEST(Animation, LayersAndWeightsCoverEachOther) {
  Scene scene;
  const ObjectId id = scene.add_group("g");
  const AnimationId right = scene.add_animation("right", stays_at("", {8, 0, 0}));
  const AnimationId up = scene.add_animation("up", stays_at("", {0, 8, 0}));
  const auto place = [&](std::vector<Player> players) {
    scene.set_players(id, std::move(players));
    scene.settle();
    return scene.world(id).origin;
  };
  expect_at(place({plays(right, 1, 0), plays(up, 0.25F, 1)}), {6, 2, 0});
  expect_at(place({plays(up, 0.25F, 1), plays(right, 1, 0)}), {6, 2, 0});  // the layer counts, not the order
  expect_at(place({plays(right, 1, 1), plays(up, 0.25F, 0)}), {8, 0, 0});  // a weight of 1 replaces what is below
  expect_at(place({plays(right, 0.5F, 1), plays(up, 0.25F, 0)}), {4, 1, 0});
  expect_at(place({plays(right, 1, 0), plays(up, 0.25F, 0)}), {6, 2, 0});  // within a layer the later one is above
  expect_at(place({plays(right, 1, 0), plays(up, 0, 1)}), {8, 0, 0});
  expect_at(place({}), {0, 0, 0});
}

TEST(Animation, WeightsAndStartOfBones) {
  Mesh mesh;
  mesh.bones = {{"root", -1, {}, {}}, {"tip", 0, {}, {}}};
  for (const Vec3& p : {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}}) {
    Vertex v;
    v.position = p;
    v.weights = {65535, 0, 0, 0};
    mesh.vertices.push_back(v);
  }
  mesh.indices = {0, 1, 2};
  mesh.details = {{0, {{0, 3, 0}}}};
  mesh.materials = {"m"};
  mesh.finish();
  Scene scene;
  const MeshId skin = scene.add_mesh("skin", std::make_shared<const Mesh>(mesh));
  const ObjectId id = scene.add_model("m", {skin, {}, true, 0, 0.2F});
  Animation both{"both", 2, {Track{}, Track{}}};
  both.tracks[0].target = "root";
  both.tracks[0].positions.push_back({0, {4, 0, 0}});
  both.tracks[1].target = "tip";
  both.tracks[1].positions.push_back({0, {0, 4, 0}});
  Player player = plays(scene.add_animation("both", std::make_shared<const Animation>(both)), 0.5F, 0);
  player.weights = {{"tip", 0.5F}};
  scene.set_players(id, {player});
  expect_at(scene.pose(id)[0].origin, {2, 0, 0});
  expect_at(scene.pose(id)[1].origin, {2, 1, 0});  // half of half, on top of its parent
  player.weights.clear();
  player.start = "tip";
  scene.set_players(id, {player});
  expect_at(scene.pose(id)[0].origin, {0, 0, 0});
  expect_at(scene.pose(id)[1].origin, {0, 2, 0});
}

TEST(Animation, TellsWhenItHasReachedItsEnd) {
  Scene scene;
  const AnimationId right = scene.add_animation("right", stays_at("", {1, 0, 0}));
  const ObjectId first = scene.add_group("a");
  const ObjectId second = scene.add_group("b");
  const ObjectId third = scene.add_group("c");
  Player once = plays(right, 1, 0);
  once.loops = false;
  scene.set_players(first, {once});
  scene.set_players(second, {once});
  scene.set_players(third, {plays(right, 1, 0)});
  std::vector<std::uint32_t> ended;
  scene.on_end = [&](ObjectId object, AnimationId animation) {
    EXPECT_TRUE(animation == right);
    ended.push_back(object.place);
  };
  scene.advance(1);
  EXPECT_TRUE(ended.empty());
  scene.advance(1.5);
  EXPECT_EQ(ended, (std::vector<std::uint32_t>{first.place, second.place}));
  scene.advance(5);
  EXPECT_EQ(ended.size(), 2U);
  scene.advance(-10);
  EXPECT_EQ(ended.size(), 4U);  // the start is an end when it runs backwards
  // The function may remove objects; a removed one is not told about.
  ended.clear();
  scene.on_end = [&](ObjectId object, AnimationId) {
    ended.push_back(object.place);
    scene.remove(second);
    scene.set_players(object, {});
  };
  scene.advance(3);
  EXPECT_EQ(ended, std::vector<std::uint32_t>{first.place});
}

TEST(Scene, ReplacedPartsTakeEffectAtOnce) {
  Scene scene;
  const MeshId mesh = scene.add_shape("shape", {});
  const MaterialId paint = scene.add_material("paint", {});
  const ObjectId id = scene.add_model("m", {mesh, {paint}, true, 0, 0.2F});
  scene.set_position(id, {0, 0, 5});
  const ObjectId sun = scene.add_light("sun", [] {
    Light light;
    light.kind = Light::Kind::directional;
    light.shadows = true;
    return light;
  }());
  scene.set_rotation(sun, Quat::angles(0, 90));
  const ObjectId camera = scene.add_camera("c", {});
  ShadowCache cache;
  const auto redrawn = [&] {
    const Frame frame = plan_frame(scene, camera, {}, &cache);
    return std::any_of(frame.faces.begin(), frame.faces.end(), [](const ShadowFace& face) { return face.redraw; });
  };
  EXPECT_TRUE(redrawn());
  EXPECT_FALSE(redrawn());

  Material red;
  red.color = {1, 0, 0};
  scene.set_material(paint, red);
  EXPECT_TRUE(redrawn());

  Shape wide;
  wide.size = {6, 1, 1};
  const std::uint64_t before = scene.revision();
  scene.replace_mesh(mesh, std::make_shared<const Mesh>(make_shape(wide)));
  EXPECT_GT(scene.revision(), before);
  EXPECT_TRUE(redrawn());
  EXPECT_NEAR(scene.box(id).high.x, 3, 1e-4);
  EXPECT_TRUE(scene.nearest({{2.5F, 0, 0}, {0, 0, 1}}));

  const AnimationId move = scene.add_animation("move", stays_at("", {0, 0, 5}));
  scene.set_players(id, {plays(move, 1, 0)});
  redrawn();
  EXPECT_FALSE(redrawn());
  scene.replace_animation(move, stays_at("", {0, 2, 5}));
  EXPECT_TRUE(redrawn());
  EXPECT_NEAR(scene.world(id).origin.y, 2, 1e-5);
}

TEST(Scene, VeryManyNamedPartsAreQuickToAdd) {
  // Searching all names for each new one would take minutes here, and the test would run into its time limit.
  Scene scene;
  const std::clock_t start = std::clock();
  const auto mesh = std::make_shared<const Mesh>(make_shape({}));
  constexpr int kCount = 150000;
  for (int i = 0; i < kCount; ++i) scene.add_material("material " + std::to_string(i), {});
  for (int i = 0; i < kCount / 3; ++i) scene.add_mesh("mesh " + std::to_string(i), mesh);
  for (int i = 0; i < kCount; ++i) ASSERT_TRUE(scene.find_material("material " + std::to_string(i)));
  EXPECT_LT(static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC, 30);
  // Names and places become free again.
  const MaterialId fifth = scene.find_material("material 5");
  const MaterialId second = scene.find_material("material 2");
  EXPECT_THROW(scene.add_material("material 5", {}), Error);
  scene.remove(fifth);
  scene.remove(second);
  EXPECT_FALSE(scene.find_material("material 5"));
  const MaterialId again = scene.add_material("material 5", {});
  EXPECT_EQ(again.place, second.place);  // the lowest free place
  EXPECT_FALSE(again == second);
  EXPECT_EQ(scene.add_material("other", {}).place, fifth.place);
  EXPECT_EQ(scene.materials().size(), static_cast<std::size_t>(kCount));
}

}  // namespace
