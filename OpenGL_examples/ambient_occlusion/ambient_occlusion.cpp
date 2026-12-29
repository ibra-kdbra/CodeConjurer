// Corners get less light from the sky. How much less is estimated from the depths of the picture itself.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "kit/noise.h"

namespace {

enum Mode { Off, FixedDirections, RandomDirections, DenseNearby, HalfSphere };
constexpr int kSamples = 24;

// Places around a point at which the depth is looked up, as parts of the radius.
std::vector<glm::vec3> samplesFor(int mode) {
  std::vector<glm::vec3> samples;
  if (mode == FixedDirections) {
    // The directions to the corners, edges and faces of a cube; the 26 without the two poles.
    for (int i = 0; i < 27 && int(samples.size()) < kSamples; ++i) {
      const glm::vec3 way(float(i % 3 - 1), float(i / 3 % 3 - 1), float(i / 9 - 1));
      if (way.x == 0 && way.z == 0) continue;
      samples.push_back(glm::normalize(way) * 0.6f);
    }
    return samples;
  }
  kit::Random random(7);
  for (int i = 0; i < kSamples; ++i) {
    // The cube root spreads the places evenly in the ball; a square brings them closer to its centre.
    const float part = (float(i) + 0.5f) / kSamples;
    samples.push_back(random.direction() * (mode == RandomDirections ? std::cbrt(part) : 0.08f + 0.92f * part * part));
  }
  return samples;
}

class AmbientOcclusion : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"ambient_occlusion", "blocks whose corners and gaps receive less light from the sky"};
    about.view = {{6.2f, 7.4f, 8.6f}, {0, 0.6f, 0.4f}};
    about.farPlane = 120;
    about.background = {0.84f, 0.89f, 0.93f};
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.choice(mode_, "Darkening",
                    {{'E', "off"},
                     {'R', "fixed directions"},
                     {'T', "random directions"},
                     {'Y', "random, more samples near the point"},
                     {'U', "random, half sphere above the surface"}});
    controls.toggle(alone_, "Shown", 'O', "only the darkening", "whole picture");
  }

  void load(kit::Stage& stage) override {
    surface_ = &stage.program({"blocks.vert", "surface.frag"});
    estimate_ = &stage.program({"fullscreen.vert", "estimate.frag"});
    smooth_ = &stage.program({"fullscreen.vert", "smooth.frag"});
    lit_ = &stage.program({"blocks.vert", "lit.frag"});

    kit::Random random(stage.seed());
    kit::MeshData scene;
    scene.add(kit::plane(60, 60), glm::vec3(0), {0.66f, 0.68f, 0.62f});
    for (int z = 0; z < 5; ++z)
      for (int x = 0; x < 5; ++x) {
        const float height = random.in(0.4f, 2.8f), shade = random.in(0.75f, 1.1f);
        scene.add(kit::box({1.5f, height, 1.5f}), glm::vec3(float(x - 2) * 2.0f, height / 2, float(z - 2) * 2.0f),
                  glm::vec3(0.30f, 0.56f, 0.34f) * shade);
      }
    scene_ = kit::Mesh(scene);
    for (int mode = FixedDirections; mode <= HalfSphere; ++mode) samples_[mode] = samplesFor(mode);
  }

  void draw(const kit::Frame& frame) override {
    const glm::ivec2 size = frame.size();
    if (mode_ != Off) {
      // First pass: normal and depth of the surface behind every pixel.
      surfaces_.resize(size);
      surfaces_.use();
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
      surface_->set("clipFromWorld", frame.clipFromWorld).set("viewFromWorld", glm::mat3(frame.viewFromWorld));
      scene_.draw(*surface_);

      // Second pass: the estimate, with a pattern of 4 x 4 pixels in it. Third pass: the mean of 4 x 4 pixels.
      rough_.resize(size);
      rough_.use();
      estimate_->set("normals", surfaces_.colour())
          .set("depths", surfaces_.depth())
          .set("clipFromView", frame.clipFromView)
          .set("viewFromClip", glm::inverse(frame.clipFromView))
          .set("samples", samples_[mode_])
          .set("turned", mode_ != FixedDirections)
          .set("onlyAbove", mode_ == HalfSphere);
      kit::drawFullscreen(*estimate_);
      even_.resize(size);
      even_.use();
      smooth_->set("rough", rough_.colour()).set("depths", surfaces_.depth()).set("viewFromClip", glm::inverse(frame.clipFromView));
      kit::drawFullscreen(*smooth_);
    }

    // Last pass: the scene as usual; the light of the sky is multiplied by the estimate.
    if (!even_.id()) even_.resize({1, 1});
    frame.canvas.use();
    if (alone_) {
      glClearColor(1, 1, 1, 1);
      glClear(GL_COLOR_BUFFER_BIT);
    }
    lit_->set("clipFromWorld", frame.clipFromWorld)
        .set("viewFromWorld", glm::mat3(1))
        .set("darkening", even_.colour())
        .set("used", mode_ != Off)
        .set("alone", alone_);
    scene_.draw(*lit_);
  }

 private:
  int mode_ = HalfSphere;
  bool alone_ = false;
  kit::Program *surface_ = nullptr, *estimate_ = nullptr, *smooth_ = nullptr, *lit_ = nullptr;
  kit::Mesh scene_;
  std::vector<glm::vec3> samples_[5];
  kit::Target surfaces_{{GL_RGBA16F}, true}, rough_{{GL_RGBA8}, false}, even_{{GL_RGBA8}, false};
};

}  // namespace

int main(int argc, char** argv) { return kit::run<AmbientOcclusion>(argc, argv); }
