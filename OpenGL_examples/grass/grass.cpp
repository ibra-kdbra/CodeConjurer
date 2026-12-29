// A meadow of blades that exist only in the shaders, drawn in two ways.
#include <cmath>

#include "kit/example.h"

namespace {

constexpr int kCornersPerBlade = 7;

class Grass : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"grass", "a meadow in the wind: copies of a blade, or blades from a geometry shader"};
    about.view = {{-3, 3.6f, 27}, {2, 0.6f, 0}};
    about.farPlane = 150;
    about.background = {0.70f, 0.82f, 0.92f};
    about.moment = 2;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine& line) override {
    controls.choice(way_, "Blades come from", {{'1', "copies in one call"}, {'2', "geometry shader"}});
    line.add("--blades", "N", "number of blades", blades_, 1, 1000000);
  }

  void load(kit::Stage& stage) override {
    ground_ = &stage.program({"ground.vert", "ground.frag"});
    copies_ = &stage.program({"copies.vert", "blade.frag"});
    geometry_ = &stage.program({"root.vert", "grow.geom", "blade.frag"});
    plane_ = kit::Mesh(kit::plane(1, 1, 220, 220));
  }

  void step(double seconds) override { time_ += seconds; }

  void draw(const kit::Frame& frame) override {
    ground_->set("clipFromWorld", frame.clipFromWorld).set("eye", frame.eye).set("haze", about().background);
    plane_.draw(*ground_);

    kit::Program& program = way_ == 0 ? *copies_ : *geometry_;
    kit::GpuTimer& timer = timers_[way_];
    program.set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("haze", about().background)
        .set("time", float(time_))
        .set("blades", blades_)
        // The smallest width that still covers a good part of a pixel at a distance of 1.
        .set("thinnest", 0.7f / (frame.clipFromView[1][1] * 0.5f * float(frame.size().y)));
    timer.start();
    if (way_ == 0) kit::drawBare(program, GL_TRIANGLE_STRIP, kCornersPerBlade, blades_);
    else kit::drawBare(program, GL_POINTS, blades_);
    timer.stop();
  }

  std::string status() const override { return std::to_string(blades_) + " blades"; }
  std::string statistics() const override {
    return "copies in one call: " + timers_[0].text() + "\ngeometry shader: " + timers_[1].text();
  }

 private:
  int way_ = 0, blades_ = 90000;
  double time_ = 0;  // a float would stand still after a day and a half
  kit::Program *ground_ = nullptr, *copies_ = nullptr, *geometry_ = nullptr;
  kit::Mesh plane_;
  kit::GpuTimer timers_[2];
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Grass>(argc, argv); }
