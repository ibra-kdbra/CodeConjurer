// One number, the height of the sun, decides about the colours of sky and land.
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

constexpr float kDaySeconds = 60;

class Sky : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"sky", "a day of one minute above a ring of stones"};
    about.view = {{0, 2.6f, 15}, {0, 5.2f, 0}};
    about.fieldOfView = 62;
    about.farPlane = 400;
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.onOff(moves_, "Sun", {'T', "sun moves"}, {'Y', "sun stands still"});
    auto place = [&](kit::Key key, const char* name, float day) {
      controls.action(key, "Place of the sun", name, [this, day] { day_ = day; });
    };
    place('V', "noon", 0.25f);
    place('B', "afternoon", 0.40f);
    place('N', "sunset", 0.497f);
    place('M', "night", 0.75f);
  }

  void load(kit::Stage& stage) override {
    sky_ = &stage.program({"fullscreen.vert", "sky.frag"});
    land_ = &stage.program({"land.vert", "land.frag"});
    kit::Random random(stage.seed());
    kit::MeshData land;
    land.add(kit::plane(500, 500, 60, 60), glm::vec3(0), {0.30f, 0.40f, 0.18f});
    for (int i = 0; i < 11; ++i) {
      const float around = glm::radians(360.0f / 11 * float(i) + 10);
      const float high = random.in(2.4f, 3.8f);
      glm::mat4 stand = glm::translate(glm::mat4(1), glm::vec3(7 * std::sin(around), high / 2 - 0.2f, 7 * std::cos(around)));
      stand = glm::rotate(stand, around + random.in(-0.2f, 0.2f), glm::vec3(0, 1, 0));
      stand = glm::rotate(stand, random.in(-0.08f, 0.08f), glm::vec3(0, 0, 1));
      land.add(kit::box({1.5f, high, 0.7f}), stand, glm::vec3(0.55f, 0.54f, 0.52f) * random.in(0.8f, 1.1f));
    }
    // Hills at the edge of the world, as flat balls.
    for (int i = 0; i < 26; ++i) {
      const float around = random.in(0, 6.28f), far = random.in(120, 210);
      const glm::mat4 hill = glm::scale(glm::translate(glm::mat4(1), glm::vec3(far * std::sin(around), -2, far * std::cos(around))),
                                        glm::vec3(random.in(30, 60), random.in(8, 24), random.in(30, 60)));
      land.add(kit::sphere(1, 40, 20), hill, glm::vec3(0.26f, 0.36f, 0.20f) * random.in(0.8f, 1.1f));
    }
    landMesh_ = kit::Mesh(land);
  }

  void step(double seconds) override {
    if (moves_) day_ = std::fmod(day_ + float(seconds) / kDaySeconds, 1.0f);
  }

  void draw(const kit::Frame& frame) override {
    sky_->set("worldFromClip", glm::inverse(frame.clipFromWorld)).set("eye", frame.eye).set("toSun", toSun());
    kit::drawFullscreen(*sky_);
    land_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("toSun", toSun());
    landMesh_.draw(*land_);
  }

  std::string status() const override {
    char text[48];
    std::snprintf(text, sizeof text, "sun at %.0f degrees", glm::degrees(std::asin(toSun().y)) + 0.0);
    return text;
  }

 private:
  // 0 sunrise, 0.25 noon, 0.5 sunset, 0.75 midnight. The way of the sun leans towards the far side.
  glm::vec3 toSun() const {
    const float around = day_ * glm::two_pi<float>();
    return glm::normalize(glm::vec3(std::cos(around) * 0.62f, std::sin(around) * 0.85f, -0.62f));
  }

  bool moves_ = true;
  float day_ = 0.07f;
  kit::Program *sky_ = nullptr, *land_ = nullptr;
  kit::Mesh landMesh_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Sky>(argc, argv); }
