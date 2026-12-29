// A flat square that looks rough, because the light is calculated with the normals of a rough one.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

class BumpMapping : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"bumpmapping", "bumps that exist only in the light"};
    about.view = {{0, 4.6f, 4.4f}, {0, 0, 0.2f}};
    about.speed = 3;
    about.moment = 1;
    about.background = {0.05f, 0.05f, 0.07f};
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(relief_, "Relief", {{'1', "gradient noise"}, {'2', "cell noise"}});
    controls.onOff(lampMoves_, "Lamp", {'V', "lamp moves"}, {'B', "lamp stands still"});
    controls.toggle(flat_, "Comparison", 'F', "without bumps", "with bumps");
    controls.toggle(grey_, "Height", 'H', "height as grey value", "with light");
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"rough.vert", "rough.frag"});
    mark_ = &stage.program({"plain.vert", "plain.frag"});
    square_ = kit::Mesh(kit::plane(5, 5));  // two triangles, whatever the picture says
    lamp_ = kit::Mesh(kit::sphere(0.06f, 12, 6));
  }

  void step(double seconds) override {
    if (lampMoves_) around_ += float(seconds) * 0.8f;
  }

  void draw(const kit::Frame& frame) override {
    const glm::vec3 lamp(2.2f * std::cos(around_), 1.1f, 2.2f * std::sin(around_));
    program_->set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("lamp", lamp)
        .set("relief", relief_)
        .set("bumpy", !flat_)
        .set("grey", grey_);
    square_.draw(*program_);
    mark_->set("clipFromModel", glm::translate(frame.clipFromWorld, lamp)).set("paint", glm::vec3(1, 0.95f, 0.8f));
    lamp_.draw(*mark_);
  }

 private:
  int relief_ = 0;
  bool lampMoves_ = true, flat_ = false, grey_ = false;
  float around_ = 0;
  kit::Program *program_ = nullptr, *mark_ = nullptr;
  kit::Mesh square_, lamp_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<BumpMapping>(argc, argv); }
