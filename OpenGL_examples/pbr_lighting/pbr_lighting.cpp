// 49 balls of one colour: from left to right more metal, from bottom to top rougher.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

constexpr int kSide = 7;
constexpr float kRadius = 0.46f, kGap = 1.12f;

class PbrLighting : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"pbr_lighting", "balls from matt to metal and from smooth to rough"};
    about.view = {{0, 4.6f, 11.2f}, {0, 4.05f, 0}};
    about.background = {0.05f, 0.06f, 0.08f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(paint_, "Material",
                    {{'1', "gold"}, {'2', "silver"}, {'3', "copper"}, {'4', "red plastic"}, {'5', "rubber"}});
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"ball.vert", "ball.frag"});
    mark_ = &stage.program({"plain.vert", "plain.frag"});
    ball_ = kit::Mesh(kit::sphere(kRadius, 48, 24));
    ground_ = kit::Mesh(kit::plane(60, 60));
    lamp_ = kit::Mesh(kit::sphere(0.07f, 12, 6));
  }

  void step(double seconds) override { around_ += float(seconds) * 0.5f; }

  void draw(const kit::Frame& frame) override {
    std::vector<glm::vec3> places;
    for (int i = 0; i < 4; ++i) {
      const float angle = around_ * (i % 2 ? -1.0f : 1.0f) + glm::half_pi<float>() * float(i) + 0.5f;
      places.push_back({5.0f * std::cos(angle), 4.4f + 2.6f * std::sin(angle), 3.4f + 0.7f * float(i % 2)});
    }
    // Amount of light that a very smooth and a white surface send back, for the five materials.
    const glm::vec3 paints[] = {{1.00f, 0.77f, 0.34f}, {0.97f, 0.96f, 0.92f}, {0.95f, 0.64f, 0.54f}, {0.72f, 0.04f, 0.03f}, {0.045f, 0.045f, 0.05f}};

    program_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("lamps", places).set("haze", about().background);
    program_->set("shift", glm::vec3(0)).set("base", glm::vec3(0.30f, 0.31f, 0.33f)).set("metal", 0.0f).set("rough", 0.65f);
    ground_.draw(*program_);
    program_->set("base", paints[paint_]);
    for (int row = 0; row < kSide; ++row)
      for (int column = 0; column < kSide; ++column) {
        // The lowest row floats a little above the ground.
        program_->set("shift", glm::vec3((float(column) - (kSide - 1) / 2) * kGap, 0.7f + float(row) * kGap, 0))
            .set("metal", float(column) / (kSide - 1))
            .set("rough", 0.06f + 0.94f * float(row) / (kSide - 1));
        ball_.draw(*program_);
      }
    for (const glm::vec3& place : places) {
      mark_->set("clipFromModel", glm::translate(frame.clipFromWorld, place)).set("paint", glm::vec3(1, 0.98f, 0.92f));
      lamp_.draw(*mark_);
    }
  }

 private:
  int paint_ = 0;
  float around_ = 0;
  kit::Program *program_ = nullptr, *mark_ = nullptr;
  kit::Mesh ball_, ground_, lamp_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<PbrLighting>(argc, argv); }
