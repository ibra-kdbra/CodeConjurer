// A planet whose air scatters the light of the sun: blue by day, orange at the border of the night.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

constexpr float kPlanet = 10;     // radius of the ground in units
constexpr float kAir = 10.7f;     // radius at which the air ends
constexpr float kSunSeconds = 40; // for one turn

class AtmosphericScattering : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"atmospheric_scattering", "a planet inside its glowing atmosphere"};
    about.view = {{0, 6, 25}, {0, 0, 0}};
    about.speed = 7;
    about.moment = 2.5;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.onOff(sunMoves_, "Sun", {'N', "sun moves"}, {'M', "sun stands still"});
  }

  void load(kit::Stage& stage) override { program_ = &stage.program({"fullscreen.vert", "planet.frag"}); }

  void step(double seconds) override {
    if (sunMoves_) around_ += float(seconds) * glm::two_pi<float>() / kSunSeconds;
  }

  // The camera may fly through the air but not through the ground.
  void guide(kit::Camera& camera) override {
    const float least = kPlanet + 0.05f, height = glm::length(camera.eye());
    if (height < 1e-3f) camera.place({0, least, 0});
    else if (height < least) camera.place(camera.eye() * (least / height));
  }

  void draw(const kit::Frame& frame) override {
    program_->set("worldFromClip", glm::inverse(frame.clipFromWorld))
        .set("eye", frame.eye)
        .set("toSun", glm::normalize(glm::vec3(std::sin(around_), 0.12f, std::cos(around_))))
        .set("planet", kPlanet)
        .set("air", kAir)
        // Width of a pixel at a distance of one unit, for a smooth edge of the planet.
        .set("pixel", 2 / (frame.clipFromView[1][1] * float(frame.size().y)));
    kit::drawFullscreen(*program_);
  }

 private:
  bool sunMoves_ = true;
  float around_ = 0.9f;
  kit::Program* program_ = nullptr;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<AtmosphericScattering>(argc, argv); }
