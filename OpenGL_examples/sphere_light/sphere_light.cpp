// The same light calculated for a facet, for a corner, or for a pixel.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

class SphereLight : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"sphere_light", "a lamp above a sphere, calculated per facet, per corner or per pixel"};
    about.view = {{0, 3.0f, 6.2f}, {0, 0.9f, 0}};
    about.camera = kit::Camera::Kind::Orbit;
    about.moment = 0.8;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(detail_, "Light is calculated",
                    {{'0', "once per facet"}, {'1', "at the corners"}, {'2', "at every pixel"}});
    controls.onOff(shiny_, "Highlight", {'S', "highlight"}, {'A', "no highlight"});
    controls.onOff(spot_, "Lamp", {'W', "spot light"}, {'Q', "light in all directions"});
    controls.choice(path_, "Movement", {{'Y', "lamp goes up and down"}, {'X', "lamp circles"}});
  }

  void load(kit::Stage& stage) override {
    lit_ = &stage.program({"lit.vert", "lit.frag"});
    mark_ = &stage.program({"plain.vert", "plain.frag"});
    const kit::MeshData ball = kit::sphere(1, 28, 14);
    round_ = kit::Mesh(ball);
    facets_ = kit::Mesh(kit::faceted(ball));  // each triangle with its own normal
    ground_ = kit::Mesh(kit::plane(8, 8, 28, 28));
    lamp_ = kit::Mesh(kit::sphere(0.06f, 12, 6));
  }

  void step(double seconds) override {
    (path_ == 0 ? rise_ : around_) += float(seconds) * (path_ == 0 ? 1.3f : 0.9f);
  }

  void draw(const kit::Frame& frame) override {
    const glm::vec3 lamp(2.1f * std::sin(around_ + 0.6f), 2.2f + 1.3f * std::sin(rise_), 2.1f * std::cos(around_ + 0.6f));
    const glm::vec3 centre(0, 1.1f, 0);
    lit_->set("lampPlace", lamp)
        .set("lampAim", glm::normalize(centre - lamp))
        .set("spot", spot_)
        .set("shiny", shiny_)
        .set("eye", frame.eye)
        .set("detail", detail_);

    lit_->set("clipFromWorld", frame.clipFromWorld).set("shift", glm::vec3(0)).set("paint", glm::vec3(0.45f, 0.55f, 0.60f));
    ground_.draw(*lit_);
    lit_->set("shift", centre).set("paint", glm::vec3(0.85f, 0.42f, 0.22f));
    (detail_ == 0 ? facets_ : round_).draw(*lit_);

    mark_->set("clipFromModel", glm::translate(frame.clipFromWorld, lamp)).set("paint", glm::vec3(1, 0.97f, 0.85f));
    lamp_.draw(*mark_);
  }

 private:
  int detail_ = 2, path_ = 1;
  bool shiny_ = true, spot_ = false;
  float rise_ = 0, around_ = 0;
  kit::Program *lit_ = nullptr, *mark_ = nullptr;
  kit::Mesh round_, facets_, ground_, lamp_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<SphereLight>(argc, argv); }
