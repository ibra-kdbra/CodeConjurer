// Hills from noise, and a camera that walks on them.
#include <cmath>
#include <optional>

#include "kit/example.h"
#include "kit/noise.h"
#include "walker.h"

namespace {

constexpr int kPoints = 512;    // along each side
constexpr float kSide = 768;    // units
constexpr float kHighest = 85;  // units above the lowest possible ground

class TerrainCamera : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"terrain_camera", "hills made of noise, to fly over and to walk on"};
    about.view = {{-120, 95, 190}, {30, 15, -60}};
    about.farPlane = 1500;
    about.nearPlane = 0.2f;
    about.moment = 4;
    about.background = {0.66f, 0.77f, 0.87f};
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.onOff(walker_.walking, "Movement", {'N', "walking"}, {'M', "flying"});
    controls.onOff(sunMoves_, "Sun", {'V', "sun moves"}, {'B', "sun stands still"});
    controls.onOff(painted_, "Colour", {'Z', "colour by height"}, {'X', "one colour"});
    controls.onOff(grey_, "Height", {'T', "height as grey value"}, {'Y', "with light"});
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"hills.vert", "hills.frag"});
    const kit::Noise noise(stage.seed());
    ground_.emplace(kPoints, kPoints, kSide / (kPoints - 1), [&](float x, float z) {
      // Wide hills with smaller ones on top. Squaring makes the valleys flat and the tops steep.
      const float wide = 0.5f + 0.5f * noise.layers(x / 210, z / 210, 6);
      return kHighest * wide * wide * 1.6f;
    });
    hills_ = kit::Mesh(ground_->mesh());
    wall_ = kit::Mesh(ground_->wall(5, 5));
  }

  void step(double seconds) override {
    if (sunMoves_) sun_ += seconds * 0.35;
  }
  void guide(kit::Camera& camera) override { walker_.guide(camera, *ground_); }

  void draw(const kit::Frame& frame) override {
    const glm::vec3 toSun = glm::normalize(glm::vec3(std::cos(sun_), 0.65, std::sin(sun_)));
    program_->set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("toSun", toSun)
        .set("haze", about().background)
        .set("heights", glm::vec2(ground_->least(), ground_->most()))
        .set("painted", painted_)
        .set("grey", grey_);
    hills_.draw(*program_);
    program_->set("painted", false);
    wall_.draw(*program_);
  }

  std::string statistics() const override { return std::to_string(hills_.triangles()) + " triangles"; }

 private:
  Walker walker_;
  bool sunMoves_ = true, painted_ = true, grey_ = false;
  double sun_ = 0;
  kit::Program* program_ = nullptr;
  std::optional<kit::HeightGrid> ground_;
  kit::Mesh hills_, wall_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<TerrainCamera>(argc, argv); }
