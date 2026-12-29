// Beams of light: fog that is bright where the sun reaches it, and dark in the shadow of the columns.
#include "../shadow_mapping/courtyard.h"

namespace {

class VolumetricLight : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"volumetric_light", "visible beams of light in a low layer of fog"};
    about.view = {{-13.5f, 1.3f, -3.6f}, {0, 3.6f, 0}};
    about.background = {0.20f, 0.25f, 0.34f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    yard_.bind(controls);
    controls.toggle(beamsOff_, "Beams", 'O', "no beams", "beams");
    controls.dial(steps_, "Steps along each view ray", {'-', "fewer steps"}, {'+', "more steps"}, {8, 128, 8},
                  [this] { return std::to_string(int(steps_)) + " steps"; });
  }

  void load(kit::Stage& stage) override {
    yard_.load(stage);
    beams_ = &stage.program({"fullscreen.vert", "beams.frag"});
  }
  void step(double seconds) override { yard_.lights.step(seconds); }

  void draw(const kit::Frame& frame) override {
    yard_.drawMap();
    if (!beamsOff_) {
      // The depth of the first visible surface, as a texture: there a view ray ends.
      seen_.resize(frame.size());
      seen_.use();
      glClear(GL_DEPTH_BUFFER_BIT);
      yard_.drawDepth(frame.clipFromWorld);
    }
    frame.canvas.use();
    yard_.drawScene(frame, about().background);
    if (beamsOff_) return;

    // The picture so far, as a texture as well.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, frame.canvas.id());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, seen_.id());
    glBlitFramebuffer(0, 0, frame.size().x, frame.size().y, 0, 0, frame.size().x, frame.size().y, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    frame.canvas.use();

    yard_.supply(*beams_);
    beams_->set("behind", seen_.colour())
        .set("seen", seen_.depth())
        .set("worldFromClip", glm::inverse(frame.clipFromWorld))
        .set("eye", frame.eye)
        .set("toLight", yard_.lights.towards())
        .set("steps", int(steps_));
    kit::drawFullscreen(*beams_);
  }

 private:
  ShadowScene yard_{3};  // starts with the low light
  bool beamsOff_ = false;
  float steps_ = 48;
  kit::Program* beams_ = nullptr;
  kit::Target seen_{{GL_RGBA8}, true};  // the scene without fog: colours and depths
};

}  // namespace

int main(int argc, char** argv) { return kit::run<VolumetricLight>(argc, argv); }
