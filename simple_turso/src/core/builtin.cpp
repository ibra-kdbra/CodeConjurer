#include "lanthorn/builtin.h"

#include <cmath>

#include "figure.h"

namespace lanthorn {
namespace {

Material plain(const Vec3& color) {
  Material m;
  m.color = color;
  return m;
}
Material patterned(const std::string& kind, const Vec3& color, std::uint32_t seed, float repeat = 1) {
  Material m;
  m.color = color;
  m.picture = Pattern{kind, 256, seed};
  m.normals = Pattern{kind, 256, seed};
  m.specular = {0.15F, 0.15F, 0.15F};
  m.repeat = {repeat, repeat};
  return m;
}

ObjectId put(Scene& scene, const std::string& name, MeshId mesh, const Vec3& position, ObjectId parent = {}, MaterialId material = {}) {
  Model model;
  model.mesh = mesh;
  if (material) model.materials.assign(scene.mesh(mesh).materials.size(), material);
  const ObjectId id = scene.add_model(name, model, parent);
  scene.set_position(id, position);
  return id;
}

MeshId shape(Scene& scene, const std::string& name, const std::string& kind, const Vec3& size, float repeat = 1, std::uint32_t seed = 1) {
  Shape s;
  s.kind = kind;
  s.size = size;
  s.repeat = repeat;
  s.seed = seed;
  return scene.add_shape(name, s);
}

void camera(Scene& scene, const Vec3& position, float yaw, float pitch, float far) {
  Camera c;
  c.far = far;
  const ObjectId id = scene.add_camera("camera", c);
  scene.set_position(id, position);
  scene.set_rotation(id, Quat::angles(yaw, pitch));
  scene.set_view(id);
}

ObjectId sun(Scene& scene, const Vec3& direction, const Vec3& color, float reach) {
  Light light;
  light.kind = Light::Kind::directional;
  light.color = color;
  light.shadows = true;
  light.shadow_distance = reach;
  light.specular = 0.5F;
  const ObjectId id = scene.add_light("sun", light);
  scene.set_rotation(id, Quat::look(direction));
  return id;
}

void rooms(Scene& scene, int count, std::uint32_t seed, const Report& report) {
  constexpr int kSide = 112;
  constexpr float kSlab = 6;
  constexpr float kHalf = kSide * kSlab / 2;
  Random random(seed);
  scene.set_ambient({0.09F, 0.09F, 0.11F});
  scene.set_background({0.02F, 0.02F, 0.04F});

  const MaterialId stone = scene.add_material("stone", patterned("slabs", {0.75F, 0.73F, 0.7F}, 3));
  const MaterialId brick = scene.add_material("brick", patterned("bricks", {0.85F, 0.75F, 0.7F}, 5));
  const MeshId slab = shape(scene, "slab", "box", {kSlab, 1, kSlab}, 1.0F / kSlab);
  const ObjectId floor = scene.add_group("floor");
  for (int z = 0; z < kSide; ++z) {
    for (int x = 0; x < kSide; ++x) put(scene, "slab", slab, {(x + 0.5F) * kSlab - kHalf, -0.5F, (z + 0.5F) * kSlab - kHalf}, floor, stone);
  }
  const MeshId wall = shape(scene, "wall", "box", {2 * kHalf, 50, 3}, 0.12F);
  put(scene, "wall", wall, {0, 25, 0}, {}, brick);
  const ObjectId across = put(scene, "wall", wall, {0, 25, 0}, {}, brick);
  scene.set_rotation(across, Quat::around({0, 1, 0}, 90));

  std::vector<MeshId> plants;
  for (std::uint32_t i = 0; i < 4; ++i) plants.push_back(shape(scene, "plant " + std::to_string(i), "plant", {2.2F, 2.4F, 2.2F}, 1, seed + i));
  const ObjectId garden = scene.add_group("plants");
  int missing = 0;
  for (int i = 0; i < count; ++i) {
    bool placed = false;
    for (int attempt = 0; attempt < 20 && !placed; ++attempt) {
      const float x = random.between(-kHalf + 2, kHalf - 2);
      const float z = random.between(-kHalf + 2, kHalf - 2);
      if (std::fabs(x) < 4 || std::fabs(z) < 4) continue;
      const float size = random.between(0.6F, 1.4F);
      const ObjectId id = put(scene, "plant", plants[random.below(4)], {x, 1.2F * size, z}, garden);
      scene.set_scale(id, {size, size, size});
      scene.set_rotation(id, Quat::around({0, 1, 0}, random.between(0, 360)));
      placed = true;
    }
    missing += placed ? 0 : 1;
  }
  if (missing != 0 && report) report(std::to_string(missing) + " plants found no place and were left out");

  const Vec3 colors[6] = {{1.0F, 0.55F, 0.25F}, {0.35F, 0.6F, 1.0F}, {0.45F, 1.0F, 0.5F}, {1.0F, 0.3F, 0.45F}, {0.95F, 0.9F, 0.45F}, {0.7F, 0.4F, 1.0F}};
  const ObjectId lamps = scene.add_group("lamps");
  // Ten by ten, 66 apart and moved by at most 3, so that no two are closer than 60. None stands inside a wall.
  for (int z = 0; z < 10; ++z) {
    for (int x = 0; x < 10; ++x) {
      Light light;
      light.color = colors[random.below(6)] * 1.3F;
      light.range = 46;
      light.shadows = true;
      const ObjectId id = scene.add_light("lamp", light, lamps);
      const float px = (static_cast<float>(x) - 4.5F) * 66 + random.between(-3, 3);
      const float py = random.between(7, 11);
      const float pz = (static_cast<float>(z) - 4.5F) * 66 + random.between(-3, 3);
      scene.set_position(id, {px, py, pz});
    }
  }
  for (int i = 0; i < 8; ++i) {
    Light light;
    light.kind = Light::Kind::spot;
    light.color = {1.6F, 1.5F, 1.3F};
    light.range = 60;
    light.angle = 55;
    light.shadows = true;
    const ObjectId id = scene.add_light("spot", light, lamps);
    const float x = (i % 2 == 0 ? -1.0F : 1.0F) * (60.0F + 66.0F * static_cast<float>(i / 4));
    const float z = (i / 2 % 2 == 0 ? -1.0F : 1.0F) * 99.0F;
    scene.set_position(id, {x, 30, z});
    scene.set_rotation(id, Quat::look({0.3F, -1, 0.2F}));
  }
  scene.set_limits({{-kHalf, 0.5F, -kHalf}, {kHalf, 120, kHalf}});
  camera(scene, {-112, 17, -118}, 38, 17, 700);
}

void boxes(Scene& scene, int count, std::uint32_t seed) {
  Random random(seed);
  scene.set_ambient({0.18F, 0.18F, 0.2F});
  scene.set_background({0.55F, 0.57F, 0.6F});
  scene.set_fog({true, {0.55F, 0.57F, 0.6F}, 30, 260});
  const MeshId box = shape(scene, "box", "box", {1, 1, 1});
  std::vector<MaterialId> paints;
  const Vec3 colors[5] = {{0.85F, 0.35F, 0.25F}, {0.25F, 0.55F, 0.75F}, {0.9F, 0.75F, 0.3F}, {0.4F, 0.65F, 0.4F}, {0.75F, 0.75F, 0.72F}};
  for (int i = 0; i < 5; ++i) paints.push_back(scene.add_material("paint " + std::to_string(i), plain(colors[i])));
  const AnimationId turn = scene.add_animation("turn", std::make_shared<const Animation>(make_movement("turn")), Movement{"turn"});
  const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count))));
  for (int i = 0; i < count; ++i) {
    const float x = (static_cast<float>(i % side) - static_cast<float>(side - 1) / 2) * 2.0F;
    const float z = (static_cast<float>(i / side) - static_cast<float>(side - 1) / 2) * 2.0F;
    const ObjectId id = put(scene, "box", box, {x, 0, z}, {}, paints[random.below(5)]);
    Player player;
    player.animation = turn;
    player.time = random.between(0, 4);
    player.speed = random.between(0.5F, 2);
    scene.set_players(id, {player});
  }
  Light light;
  light.kind = Light::Kind::directional;
  light.color = {0.9F, 0.86F, 0.8F};
  const ObjectId id = scene.add_light("sun", light);
  scene.set_rotation(id, Quat::look({0.4F, -0.8F, 0.45F}));
  camera(scene, {-9, 14, -38}, 14, 20, 320);
}

void crowd(Scene& scene, int count, std::uint32_t seed) {
  Random random(seed);
  scene.set_ambient({0.22F, 0.23F, 0.27F});
  scene.set_background({0.45F, 0.55F, 0.72F});
  scene.set_fog({true, {0.45F, 0.55F, 0.72F}, 25, 140});
  const MaterialId paving = scene.add_material("paving", patterned("slabs", {0.7F, 0.68F, 0.64F}, 7, 1));
  put(scene, "floor", shape(scene, "floor", "box", {100, 1, 100}, 0.2F), {0, -0.5F, 0}, {}, paving);
  constexpr float kHeight = 1.8F;
  std::vector<MeshId> figures;
  const Vec3 shirts[5] = {{0.7F, 0.2F, 0.18F}, {0.2F, 0.4F, 0.65F}, {0.8F, 0.65F, 0.2F}, {0.3F, 0.55F, 0.3F}, {0.75F, 0.75F, 0.78F}};
  for (int i = 0; i < 5; ++i) {
    const MeshId id = shape(scene, "figure " + std::to_string(i), "figure", {0.66F, kHeight, 0.4F});
    std::vector<Material> materials = scene.mesh(id).materials;
    for (std::size_t m = 0; m < materials.size(); ++m) {
      const std::string& part = scene.mesh(id).mesh->materials[m];
      if (part == "shirt") materials[m] = patterned("cloth", shirts[i], static_cast<std::uint32_t>(i + 1), 6);
      if (part == "trousers") materials[m] = patterned("cloth", materials[m].color * 1.3F, 9, 6);
    }
    scene.replace_mesh(id, scene.mesh(id).mesh, materials);
    figures.push_back(id);
  }
  const AnimationId walk = scene.add_animation("walk", std::make_shared<const Animation>(make_movement("walk")), Movement{"walk"});
  const AnimationId turn = scene.add_animation("turn", std::make_shared<const Animation>(make_movement("turn")), Movement{"turn"});
  const Animation steps = make_movement("walk");
  const float stride = walk_length() * kHeight;  // the way that the feet cover in one second
  for (int i = 0; i < count; ++i) {
    // Everybody walks a circle: a turning point on the floor carries the figure around.
    const float radius = random.between(2, 9);
    const ObjectId centre = scene.add_group("path");
    scene.set_position(centre, {random.between(-49 + radius, 49 - radius), 0, random.between(-49 + radius, 49 - radius)});
    const ObjectId figure = put(scene, "walker", figures[random.below(5)], {radius, kHeight / 2, 0}, centre);
    const bool back = random.below(2) == 0;
    scene.set_rotation(figure, Quat::around({0, 1, 0}, back ? 0.0F : 180.0F));
    const float pace = random.between(0.8F, 1.15F);
    Player going;
    going.animation = turn;
    going.time = random.between(0, 4);
    // "turn" makes a quarter turn per second, against the clock for negative speeds.
    going.speed = (back ? -1.0F : 1.0F) * pace * stride / (radius * kPi / 2);
    scene.set_players(centre, {going});
    Player legs;
    legs.animation = walk;
    legs.time = random.between(0, steps.length);
    legs.speed = pace;
    scene.set_players(figure, {legs});
  }
  sun(scene, {0.5F, -0.75F, 0.4F}, {0.95F, 0.9F, 0.8F}, 70);
  scene.set_limits({{-50, 0.3F, -50}, {50, 60, 50}});
  camera(scene, {-7, 6.5F, -22}, 16, 15, 300);
}

}  // namespace

const std::vector<std::string>& builtin_kinds() {
  static const std::vector<std::string> kinds{"rooms", "boxes", "crowd"};
  return kinds;
}

Scene make_builtin(const std::string& kind, int count, std::uint32_t seed, const Report& report) {
  if (count > kMostObjects) throw Error("a scene can have at most 1000000 objects");
  Scene scene;
  if (kind == "rooms") rooms(scene, count < 0 ? 10000 : count, seed, report);
  else if (kind == "boxes") boxes(scene, count < 0 ? 63001 : count, seed);
  else if (kind == "crowd") crowd(scene, count < 0 ? 500 : count, seed);
  else throw Error("there is no built-in scene '" + kind + "'");
  return scene;
}

}  // namespace lanthorn
