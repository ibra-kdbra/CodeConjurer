// Pictures without a screen, compared with calculated values and with each other.
#include <gtest/gtest.h>

#include <cmath>

#include "lanthorn/builtin.h"
#include "lanthorn/pool.h"
#include "lanthorn/renderer.h"

using namespace lanthorn;

namespace {

class Drawing : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    context = new Headless();
    renderer = new Renderer(&Headless::get_proc, true);
  }
  static void TearDownTestSuite() {
    delete renderer;
    delete context;
  }
  static Picture picture(const Scene& scene, const RenderOptions& options = {}, FrameStats* stats = nullptr, int width = 320, int height = 180) {
    return renderer->capture(scene, scene.view(), width, height, options, stats);
  }
  static Headless* context;
  static Renderer* renderer;
};
Headless* Drawing::context = nullptr;
Renderer* Drawing::renderer = nullptr;

// A white floor seen from 10 units above, no ambient light.
struct Floor {
  Scene scene;
  ObjectId floor;
  MaterialId white;
  Floor() {
    scene.set_ambient({});
    Material m;
    white = scene.add_material("white", m);
    Shape shape;
    shape.size = {30, 1, 30};
    const MeshId mesh = scene.add_shape("floor", shape);
    floor = scene.add_model("floor", {mesh, {white}, true, 0, 0.2F});
    scene.set_position(floor, {0, -0.5F, 0});
    Camera camera;
    camera.fov = 60;
    const ObjectId id = scene.add_camera("c", camera);
    scene.set_position(id, {0, 10, 0});
    scene.set_rotation(id, Quat::angles(0, 90));
    scene.set_view(id);
  }
  ObjectId light(const Light& light, const Vec3& position, float pitch = 90) {
    const ObjectId id = scene.add_light("l", light);
    scene.set_position(id, position);
    scene.set_rotation(id, Quat::angles(0, pitch));
    return id;
  }
};

TEST_F(Drawing, DirectionalLightAtAnAngle) {
  const float expected[][2] = {{0, 255}, {30, 221}, {60, 128}};
  for (const auto& e : expected) {
    Floor f;
    Light light;
    light.kind = Light::Kind::directional;
    f.light(light, {}, 90 - e[0]);
    for (const Shadows shadows : {Shadows::off, Shadows::normal, Shadows::soft}) {
      // With shadows the lit floor must stay as bright: no stripes.
      light.shadows = true;
      f.scene.set_light(f.scene.find("l"), light);
      const Picture p = picture(f.scene, {shadows, false, true, false, false, {}});
      for (int x = 100; x < 220; x += 7) EXPECT_NEAR(p.pixel(x, 90)[0], e[1], 2) << e[0] << " " << name_of(shadows);
    }
  }
}

TEST_F(Drawing, PointLightFallsOff) {
  Floor f;
  Light light;
  light.shadows = true;
  f.light(light, {0, 2, 0});
  const Picture p = picture(f.scene);
  EXPECT_NEAR(p.pixel(160, 90)[0], 245, 2);
  EXPECT_NEAR(p.pixel(206, 90)[0], 123, 2);
}

TEST_F(Drawing, ManyLightsAddUp) {
  Floor f;
  Light light;
  light.color = {0.03F, 0.03F, 0.03F};
  light.range = 10000;
  light.specular = 0;
  int count = 0;
  for (const auto& e : {std::pair<int, int>{8, 61}, {16, 122}, {24, 184}, {32, 245}}) {
    for (; count < e.first; ++count) f.light(light, {0, 2, 0});
    EXPECT_NEAR(picture(f.scene).pixel(160, 90)[0], e.second, 2) << e.first;
  }
  light.color = {0.003F, 0.003F, 0.003F};
  for (const ObjectId id : f.scene.find({std::nullopt, ObjectType::light, kAllLayers, {}, false})) f.scene.set_light(id, light);
  for (; count < 300; ++count) f.light(light, {0, 2, 0});
  FrameStats stats;
  EXPECT_NEAR(picture(f.scene, {}, &stats).pixel(160, 90)[0], 230, 2);
  EXPECT_EQ(stats.lights, 300U);
}

TEST_F(Drawing, NormalsFollowScalesAndFlatNormalMapsChangeNothing) {
  Scene scene;
  scene.set_ambient({});
  const ObjectId camera = scene.add_camera("c", {});
  scene.set_position(camera, {0, 0, -10});
  scene.set_view(camera);
  Light light;
  light.kind = Light::Kind::directional;
  scene.add_light("l", light);
  const MeshId mesh = scene.add_shape("box", {});
  const ObjectId parent = scene.add_group("g");
  scene.set_scale(parent, {4, 1, 1});
  const ObjectId box = scene.add_model("b", {mesh, {}, true, 0, 0.2F}, parent);
  Material white;
  scene.replace_mesh(mesh, scene.mesh(mesh).mesh, {white});
  scene.set_rotation(box, Quat::around({0, 1, 0}, 45));
  // The face whose normal is (-sin 45, 0, -cos 45) before the scale of the parent.
  EXPECT_NEAR(picture(scene).pixel(150, 90)[0], 247, 2);
  const Picture plain = picture(scene);
  white.normals = std::string("none.png");  // a missing normal map counts as flat
  scene.replace_mesh(mesh, scene.mesh(mesh).mesh, {white});
  EXPECT_EQ(picture(scene).bytes, plain.bytes);
}

TEST_F(Drawing, AmbientOcclusionLeavesAFlatSurfaceAlone) {
  Floor f;
  f.scene.set_ambient({0.8F, 0.8F, 0.8F});
  RenderOptions options;
  options.ambient_occlusion = true;
  const Picture with = picture(f.scene, options), without = picture(f.scene);
  for (std::size_t i = 0; i < with.bytes.size(); i += 4) ASSERT_GE(with.bytes[i], without.bytes[i] * 98 / 100);
}

TEST_F(Drawing, KeptShadowMapsAreNeverVisible) {
  Floor f;
  Scene& scene = f.scene;
  scene.set_ambient({0.1F, 0.1F, 0.1F});
  const MeshId mesh = scene.add_shape("cube", {});
  const MeshId ball = scene.add_shape("ball", {"sphere"});
  std::vector<ObjectId> boxes;
  for (int i = 0; i < 4; ++i) {
    boxes.push_back(scene.add_model("b", {mesh, {}, true, 0, 0.2F}));
    scene.set_position(boxes.back(), {static_cast<float>(i) * 2 - 3, 1, 0});
  }
  Light light;
  light.shadows = true;
  light.range = 30;
  const ObjectId point = f.light(light, {1, 5, 1});
  light.kind = Light::Kind::spot;
  light.angle = 90;
  const ObjectId spot = f.light(light, {-4, 6, 0});
  light.kind = Light::Kind::directional;
  light.color = {0.3F, 0.3F, 0.3F};
  f.light(light, {}, 50);
  Renderer fresh(&Headless::get_proc, true);
  FrameStats stats;
  const auto compare = [&](const char* what, const RenderOptions& options = {}) {
    fresh.reset();
    const Picture kept = picture(scene, options, &stats);
    EXPECT_EQ(kept.bytes, fresh.capture(scene, scene.view(), 320, 180, options).bytes) << what;
  };
  compare("start");
  compare("again");
  picture(scene, {}, &stats);
  EXPECT_EQ(stats.maps_drawn, 0U);
  EXPECT_EQ(stats.maps_kept, 9U);
  scene.set_position(boxes[0], {-3, 1, 2}), compare("moved");
  EXPECT_GT(stats.maps_drawn, 0U);
  scene.set_visible(boxes[1], false), compare("hidden");
  scene.set_visible(boxes[1], true), compare("shown");
  scene.remove(boxes[2]), compare("removed");
  Material material;
  material.blend = Blend::add;
  scene.set_material(f.white, material), compare("material");
  Model model = scene.model(boxes[3]);
  model.throws_shadow = false;
  scene.set_model(boxes[3], model), compare("casts no shadow");
  model.throws_shadow = true, model.mesh = ball;
  scene.set_model(boxes[3], model), compare("mesh");
  scene.set_position(point, {2, 4, 1}), compare("light moved");
  Light changed = scene.light(spot);
  changed.angle = 60, scene.set_light(spot, changed), compare("angle");
  changed.range = 9, scene.set_light(spot, changed), compare("range");
  changed.bias = 3, changed.shadow_size = 128, scene.set_light(spot, changed), compare("bias and size");
  compare("shadows off", {Shadows::off, false, true, false, false, {}});
  compare("shadows soft", {Shadows::soft, false, true, false, false, {}});
  compare("shadows on");
}

TEST_F(Drawing, ShadowsFallWhereTheyShould) {
  Floor f;
  Light light;
  light.shadows = true;
  light.range = 100;
  f.light(light, {0, 6, 0});
  const MeshId mesh = f.scene.add_shape("cube", {});
  const ObjectId box = f.scene.add_model("b", {mesh, {}, true, 0, 0.2F});
  f.scene.set_position(box, {2, 1, 0});
  const Picture with = picture(f.scene), without = picture(f.scene, {Shadows::off, false, true, false, false, {}});
  // Behind the box, seen from the light: from x = 2.3 to 5 at the floor.
  EXPECT_LT(with.pixel(209, 90)[0], 10);
  EXPECT_GT(without.pixel(209, 90)[0], 100);
  EXPECT_EQ(with.pixel(100, 90)[0], without.pixel(100, 90)[0]);
}

TEST_F(Drawing, OcclusionCullingAndThreadsDoNotChangeThePicture) {
  Scene scene = make_builtin("rooms", 1500);
  Pool pool(4);
  Renderer other(&Headless::get_proc, true);
  const ObjectId camera = scene.view();
  std::size_t hidden = 0;
  // Marks that are drawn over everything are never hidden.
  Material mark;
  mark.color = {1, 0, 1};
  mark.lit = mark.depth_test = false;
  const MaterialId over = scene.add_material("mark", mark);
  const MeshId ball = scene.add_shape("mark", {"sphere"});
  for (int i = 0; i < 40; ++i) scene.set_position(scene.add_model("mark", {ball, {over}}), {static_cast<float>(i % 8) * 9 - 32, 1, static_cast<float>(i / 8) * 12 - 24});
  for (int view = 0; view < 6; ++view) {
    scene.set_rotation(camera, Quat::angles(static_cast<float>(view) * 60, 10));
    Camera c = scene.camera(camera);
    c.flipped = view == 5;
    scene.set_camera(camera, c);
    FrameStats stats;
    picture(scene, {}, &stats);
    const Picture with = picture(scene, {}, &stats);
    hidden += stats.occluded;
    RenderOptions off;
    off.occlusion_culling = false;
    scene.use(&pool);
    EXPECT_EQ(with.bytes, other.capture(scene, camera, 320, 180, off, nullptr, &pool).bytes) << view;
    scene.use(nullptr);
  }
  EXPECT_GT(hidden, 0U);
}

TEST_F(Drawing, EmptyScenesAndNewMeshes) {
  Scene scene;
  scene.set_background({1, 0, 0});
  EXPECT_EQ(renderer->capture(scene, {}, 16, 16, {}).pixel(8, 8)[0], 255);
  scene.set_view(scene.add_camera("c", {}));
  EXPECT_EQ(renderer->capture(scene, scene.view(), 16, 16, {}).pixel(8, 8)[0], 255);
  EXPECT_THROW(renderer->capture(scene, scene.view(), 0, 16, {}), Error);
  RenderOptions everything;
  everything.show_boxes = everything.show_shadow_maps = true;
  everything.text = {"Abc 123 ?!"};
  const Scene crowd = make_builtin("crowd", 20);
  EXPECT_NE(picture(crowd, everything).bytes, picture(crowd).bytes);
}

TEST_F(Drawing, ShaderErrorsNameFileAndLine) {
  const ShaderSource source = [](const std::string& name) -> std::optional<std::string> {
    if (name == "main.glsl") return "#include \"inner.glsl\"\nvoid main() {}\n";
    return "// one\n// two\nfloat broken = ;\n";
  };
  try {
    renderer->build_program("main.glsl", {}, source);
    FAIL();
  } catch (const Error& error) {
    EXPECT_NE(std::string(error.what()).find("inner.glsl:3"), std::string::npos) << error.what();
  }
}

TEST(Graphics, CanBeStartedAgain) {
  for (int i = 0; i < 3; ++i) {
    Headless context;
    Renderer renderer(&Headless::get_proc, true);
    const Scene scene = make_builtin("boxes", 9);
    EXPECT_EQ(renderer.capture(scene, scene.view(), 32, 32, {}).width(), 32);
  }
}

}  // namespace

namespace {

int red_at(const Picture& p, int x, int y) { return p.pixel(x, y)[0]; }

// World units from the middle of the floor to the middle of a pixel: the camera is 10 above and sees 60 degrees from top to bottom.
RenderOptions unshadowed() {
  RenderOptions options;
  options.shadows = Shadows::off;
  return options;
}
float from_middle(int pixel, int size) { return (static_cast<float>(pixel) + 0.5F - static_cast<float>(size) / 2) * (2 * 10 * std::tan(radians(30)) / 180); }

TEST_F(Drawing, FogGrowsLinearlyWithTheDistance) {
  Floor f;
  f.scene.set_ambient({1, 1, 1});
  f.scene.set_fog({true, {0, 0, 0}, 8, 14});
  const Picture seen = picture(f.scene, unshadowed());
  for (const int x : {160, 240, 319}) {
    const float away = std::hypot(10.0F, from_middle(x, 320), from_middle(90, 180));
    const float expected = 255 * (1 - clamp((away - 8) / 6, 0, 1));
    EXPECT_NEAR(red_at(seen, x, 90), expected, 2) << x;
  }
}

TEST_F(Drawing, SpotLightFallsOffTowardsItsEdge) {
  Floor f;
  Light light;
  light.kind = Light::Kind::spot;
  light.range = 20;
  light.angle = 90;
  f.light(light, {0, 5, 0});
  const Picture seen = picture(f.scene, unshadowed());
  const float cone = std::cos(radians(45));
  for (const int x : {160, 190, 220, 230, 280}) {
    const float away = std::hypot(5.0F, from_middle(x, 320), from_middle(90, 180));
    const float along = 5 / away;
    const float expected = 255 * (1 - (away / 20) * (away / 20)) * clamp((along - cone) / (1 - cone), 0, 1) * along;
    EXPECT_NEAR(red_at(seen, x, 90), expected, 2) << x;
  }
}

TEST_F(Drawing, GlossFollowsTheHalfVector) {
  for (const float shininess : {4.0F, 16.0F, 64.0F}) {
    Floor f;
    Material m;
    m.color = {};
    m.specular = {1, 1, 1};
    m.shininess = shininess;
    f.scene.set_material(f.white, m);
    Light light;
    light.kind = Light::Kind::directional;
    light.specular = 0.8F;
    f.light(light, {}, 50);  // 40 degrees from straight above
    const Picture seen = picture(f.scene, unshadowed());
    // The eye is straight above the middle, so the half vector is 20 degrees from the normal.
    EXPECT_NEAR(red_at(seen, 160, 90), 255 * 0.8F * std::pow(std::cos(radians(20)), shininess), 3) << shininess;
  }
}

}  // namespace
