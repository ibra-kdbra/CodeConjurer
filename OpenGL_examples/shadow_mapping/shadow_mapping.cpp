// Shadows from a depth picture taken from the place of the light, read in seven ways.
#include "courtyard.h"

namespace {

class ShadowMapping : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"shadow_mapping", "a courtyard with shadows, filtered in different ways"};
    about.view = {{-6.5f, 8.5f, 14.5f}, {0.5f, 1.4f, 0}};
    about.background = {0.60f, 0.72f, 0.82f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override { yard_.bind(controls); }
  void load(kit::Stage& stage) override { yard_.load(stage); }
  void step(double seconds) override { yard_.lights.step(seconds); }

  void draw(const kit::Frame& frame) override {
    yard_.drawMap();
    frame.canvas.use();
    yard_.drawScene(frame, about().background);
  }

 private:
  ShadowScene yard_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<ShadowMapping>(argc, argv); }
