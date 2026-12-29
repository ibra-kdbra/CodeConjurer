// A pool: the picture is put together from what is mirrored and what is seen through the surface.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

// The surface of the water is the plane y = 0; the edge of the pool is a little higher.
constexpr float kLength = 16, kWidth = 10, kRim = 0.35f;

kit::MeshData poolside(unsigned seed) {
  kit::MeshData scene;
  // Four blocks around the hole; their inner sides are the walls of the pool.
  const glm::vec3 stone(0.56f, 0.52f, 0.44f), tile(0.55f, 0.74f, 0.76f);
  const float deep = 5, wide = 14;
  const float middle = (kRim - deep) / 2, high = kRim + deep;
  for (const float side : {-1.0f, 1.0f}) {
    scene.add(kit::box({kLength + 2 * wide, high, wide}), glm::vec3(0, middle, side * (kWidth + wide) / 2), stone);
    scene.add(kit::box({wide, high, kWidth}), glm::vec3(side * (kLength + wide) / 2, middle, 0), stone);
  }
  // The floor goes down in four steps, so the same tiles are seen through more and more water.
  for (int step = 0; step < 4; ++step) {
    const float part = kLength / 4, depth = 0.6f + 1.1f * float(step);
    for (int i = 0; i < 10; ++i) {  // 2 x 5 tiles
      const float size = kWidth / 5, x = -kLength / 2 + part * float(step) + size * (float(i % 2) + 0.5f);
      const glm::vec3 place(x, -depth - 2.5f, -kWidth / 2 + size * (float(i / 2) + 0.5f));
      scene.add(kit::box({size, 5, size}), place, (i / 2 + i % 2) % 2 ? tile : tile * 0.62f);
    }
  }
  kit::Random random(seed);
  const glm::vec3 paints[] = {{0.86f, 0.30f, 0.22f}, {0.93f, 0.72f, 0.24f}, {0.90f, 0.88f, 0.84f}};
  for (int i = 0; i < 14; ++i) {
    const float x = random.in(-7.5f, 7.5f), radius = random.in(0.16f, 0.32f);
    const float floor = -0.6f - 1.1f * std::floor((x + kLength / 2) / (kLength / 4));
    scene.add(kit::sphere(radius, 18, 10), glm::vec3(x, floor + radius, random.in(-4.5f, 4.5f)), paints[i % 3]);
  }
  // Above the water: posts with rings, one of them standing in the pool, and a gate.
  for (int i = 0; i < 5; ++i) {
    const float x = -6.4f + 3.2f * float(i), z = i == 3 ? -2.0f : -kWidth / 2 - 0.7f, low = i == 3 ? -5.0f : kRim;
    scene.add(kit::cone(0.2f, 0.2f, 2.6f - low, 20), glm::vec3(x, low, z), {0.92f, 0.90f, 0.86f});
    for (int ring = 0; ring < 3; ++ring)
      scene.add(kit::cone(0.24f, 0.24f, 0.3f, 20), glm::vec3(x, 0.75f + 0.65f * float(ring), z), paints[0]);
    scene.add(kit::sphere(0.34f, 24, 12), glm::vec3(x, 2.75f, z), paints[1]);
  }
  for (const float side : {-1.0f, 1.0f})
    scene.add(kit::box({0.6f, 3.4f, 0.6f}), glm::vec3(-10.2f, kRim + 1.7f, side * 2), {0.36f, 0.42f, 0.54f});
  scene.add(kit::box({0.8f, 0.6f, 5.6f}), glm::vec3(-10.2f, kRim + 3.7f, 0), {0.36f, 0.42f, 0.54f});
  return scene;
}

class Water : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"water", "a pool with waves, a mirror picture and a view to the bottom"};
    about.view = {{5.8f, 3.6f, 10.2f}, {-0.6f, -0.4f, -1.2f}};
    about.background = {0.56f, 0.72f, 0.86f};
    about.moment = 2;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(waves_, "Waves",
                    {{'E', "long waves"}, {'R', "crossing waves"}, {'T', "rings from drops"}, {'Y', "ripples"}});
    controls.choice(light_, "Light",
                    {{'V', "high sun"}, {'B', "circling sun"}, {'N', "evening sun"}, {'M', "cool light from behind"}});
    controls.toggle(dark_, "Comparison", 'O', "light off", "light on");
  }

  void load(kit::Stage& stage) override {
    scene_ = &stage.program({"poolside.vert", "poolside.frag"});
    surface_ = &stage.program({"surface.vert", "surface.frag"});
    poolside_ = kit::Mesh(poolside(stage.seed()));
    water_ = kit::Mesh(kit::plane(kLength, kWidth, 160, 100));
  }

  void step(double seconds) override {
    time_ += seconds;
    if (light_ == 1) circle_ += float(seconds) * 0.5f;
  }

  void draw(const kit::Frame& frame) override {
    // `side` is 1 for an eye above the water and -1 for one below. Everything else is the same.
    const float side = frame.eye.y >= 0 ? 1.0f : -1.0f;
    const glm::mat4 mirror = glm::scale(glm::mat4(1), glm::vec3(1, -1, 1));

    // First picture: the half with the eye, seen from the mirrored place.
    glEnable(GL_CLIP_DISTANCE0);
    mirrored_.resize(frame.size());
    begin(mirrored_);
    drawScene(frame.clipFromWorld * mirror, frame.eye * glm::vec3(1, -1, 1), side);
    // Second picture: the other half, seen from the real place.
    behind_.resize(frame.size());
    begin(behind_);
    drawScene(frame.clipFromWorld, frame.eye, -side);
    glDisable(GL_CLIP_DISTANCE0);

    frame.canvas.use();
    drawScene(frame.clipFromWorld, frame.eye, 0);
    supplyWaves(*surface_);
    surface_->set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("toSun", toSun())
        .set("sunlight", sunlight())
        .set("mirrored", mirrored_.colour())
        .set("behind", behind_.colour());
    water_.draw(*surface_);
  }

 private:
  static void begin(const kit::Target& target) {
    target.use();
    const glm::vec3 sky = about().background;
    glClearColor(sky.r, sky.g, sky.b, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }

  // `keep`: 1 only the part above the water, -1 only the part below, 0 everything.
  void drawScene(const glm::mat4& clipFromWorld, const glm::vec3& eye, float keep) {
    supplyWaves(*scene_);
    scene_->set("clipFromWorld", clipFromWorld)
        .set("eye", eye)
        .set("keep", keep)
        .set("toSun", toSun())
        .set("sunlight", sunlight());
    poolside_.draw(*scene_);
  }

  void supplyWaves(kit::Program& program) const { program.set("waves", waves_).set("time", float(time_)); }

  glm::vec3 toSun() const {
    switch (light_) {
      case 0: return glm::normalize(glm::vec3(-0.35f, 1.3f, -0.45f));
      case 1: return glm::normalize(glm::vec3(std::cos(circle_), 0.9f, std::sin(circle_)));
      case 2: return glm::normalize(glm::vec3(-1.0f, 0.42f, -0.7f));
      default: return glm::normalize(glm::vec3(0.5f, 0.8f, 1.0f));
    }
  }
  glm::vec3 sunlight() const {
    if (dark_) return glm::vec3(0);
    const glm::vec3 lights[] = {{1.05f, 1.0f, 0.9f}, {1.0f, 0.95f, 0.85f}, {1.15f, 0.66f, 0.36f}, {0.70f, 0.80f, 0.95f}};
    return lights[light_];
  }

  int waves_ = 0, light_ = 0;
  bool dark_ = false;
  double time_ = 0;  // a float would stand still after a day and a half
  float circle_ = 3.6f;
  kit::Program *scene_ = nullptr, *surface_ = nullptr;
  kit::Mesh poolside_, water_;
  kit::Target mirrored_{{GL_RGBA8}, true}, behind_{{GL_RGBA8}, true};
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Water>(argc, argv); }
