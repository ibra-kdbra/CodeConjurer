// 18 triangles; the graphics card divides them until they follow a wavy surface.
#include "kit/example.h"

namespace {

class Tessellation : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"tessellation_shader", "18 triangles that the graphics card divides into waves"};
    about.view = {{0, 5.4f, 10.5f}, {0, -0.4f, 0.4f}};
    about.major = 4;
    about.minor = 0;
    about.background = {0.90f, 0.91f, 0.88f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.onOff(wire_, "Triangles", {'M', "wire frame"}, {'N', "surface"});
    std::vector<kit::Controls::Entry> levels = {{'0', "level by distance"}};
    for (int level = 1; level <= 9; ++level) levels.push_back({'0' + level, "level " + std::to_string(level)});
    controls.choice(level_, "Division", levels);
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"patch.vert", "patch.tesc", "patch.tese", "patch.frag"});
    patches_ = kit::Mesh(kit::plane(12, 12, 3, 3));
  }

  void step(double seconds) override { time_ += seconds; }

  void draw(const kit::Frame& frame) override {
    program_->set("clipFromWorld", frame.clipFromWorld)
        .set("eye", frame.eye)
        .set("time", float(time_))
        .set("fixedLevel", level_)
        .set("wire", wire_);
    glPatchParameteri(GL_PATCH_VERTICES, 3);  // each patch is a triangle
    if (wire_) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    patches_.draw(*program_, GL_PATCHES);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  }

  std::string statistics() const override { return std::to_string(patches_.triangles()) + " patches"; }

 private:
  bool wire_ = false;
  int level_ = 0;
  double time_ = 0;  // a float would stand still after a day and a half
  kit::Program* program_ = nullptr;
  kit::Mesh patches_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Tessellation>(argc, argv); }
