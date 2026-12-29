// Fire and snow without a memory: where a particle is follows from its number and the time.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

class Particles : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"particles", "a camp fire while snow is falling"};
    about.view = {{0.5f, 2.3f, 8.5f}, {0, 1.7f, 0}};
    about.background = {0.035f, 0.045f, 0.085f};
    about.moment = 5;
    return about;
  }

  void bind(kit::Controls&, kit::CommandLine& line) override {
    line.add("--particles", "N", "number of particles, a fifth of them for the fire", count_, 0, 100000);
  }

  void load(kit::Stage& stage) override {
    land_ = &stage.program({"land.vert", "land.frag"});
    snow_ = &stage.program({"snow.vert", "snow.frag"});
    fire_ = &stage.program({"fire.vert", "fire.frag"});

    kit::Random random(stage.seed());
    kit::MeshData land;
    land.add(kit::plane(60, 60), glm::vec3(0), {0.72f, 0.78f, 0.88f});
    for (int i = 0; i < 7; ++i) {  // logs that lean on each other
      const float around = glm::radians(360.0f / 7 * float(i));
      glm::mat4 log = glm::translate(glm::mat4(1), glm::vec3(1.0f * std::sin(around), 0, 1.0f * std::cos(around)));
      log = glm::rotate(log, around, glm::vec3(0, 1, 0));
      log = glm::rotate(log, glm::radians(-62.0f), glm::vec3(1, 0, 0));
      land.add(kit::cone(0.13f, 0.10f, 1.25f, 10), log, glm::vec3(0.25f, 0.15f, 0.09f));
    }
    for (int i = 0; i < 9; ++i) {
      const float around = random.in(0, 6.28f);
      const glm::vec3 place(1.6f * std::sin(around), 0.08f, 1.6f * std::cos(around));
      land.add(kit::sphere(random.in(0.16f, 0.26f), 12, 8), place, glm::vec3(0.36f, 0.36f, 0.40f));
    }
    for (int i = 0; i < 22; ++i) {  // firs
      const float around = random.in(0, 6.28f), far = random.in(6, 17), high = random.in(3, 6);
      const glm::vec3 place(far * std::sin(around), 0, far * std::cos(around) - 6);
      if (glm::length(place) < 4.5f || place.z > 3) continue;
      land.add(kit::cone(0.16f, 0.12f, 1, 8), place, glm::vec3(0.22f, 0.15f, 0.11f));
      for (int j = 0; j < 4; ++j) {
        const float part = float(j) / 4;
        land.add(kit::cone(high * 0.27f * (1 - part * 0.7f), 0, high * 0.42f, 14),
                 place + glm::vec3(0, 0.6f + high * 0.62f * part, 0), glm::vec3(0.12f, 0.24f, 0.18f));
      }
    }
    landMesh_ = kit::Mesh(land);
  }

  void step(double seconds) override { time_ += seconds; }

  void draw(const kit::Frame& frame) override {
    land_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("time", float(time_)).set("haze", about().background);
    landMesh_.draw(*land_);

    const int flames = count_ / 5, flakes = count_ - flames;
    const glm::vec3 right(frame.viewFromWorld[0][0], frame.viewFromWorld[1][0], frame.viewFromWorld[2][0]);
    const glm::vec3 up(frame.viewFromWorld[0][1], frame.viewFromWorld[1][1], frame.viewFromWorld[2][1]);
    for (kit::Program* program : {snow_, fire_})
      program->set("clipFromWorld", frame.clipFromWorld).set("time", float(time_)).set("right", right).set("up", up);

    // Flakes are solid. The depth buffer sorts them, and soft edges come from the samples of each pixel.
    if (frame.samples > 0) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    if (flakes > 0) kit::drawBare(*snow_, GL_TRIANGLE_STRIP, 4, flakes);
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);

    // Flames only add light. A sum does not depend on the order, so nothing has to be sorted; they are
    // hidden by solid things but do not hide each other.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    fire_->set("glow", 0.10f * std::pow(1500.0f / float(std::max(flames, 150)), 0.8f));
    if (flames > 0) kit::drawBare(*fire_, GL_TRIANGLE_STRIP, 4, flames);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
  }

  std::string status() const override { return std::to_string(count_) + " particles"; }

 private:
  int count_ = 12000;
  double time_ = 0;  // a float would stand still after a day and a half
  kit::Program *land_ = nullptr, *snow_ = nullptr, *fire_ = nullptr;
  kit::Mesh landMesh_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Particles>(argc, argv); }
