// What an example has to provide, and what it gets from the common part.
#pragma once
#include <functional>
#include <glm/glm.hpp>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "kit/camera.h"
#include "kit/commandline.h"
#include "kit/controls.h"
#include "kit/gpu.h"
#include "kit/program.h"

namespace kit {

struct About {
  const char* name;
  const char* summary;
  View view{};
  Camera::Kind camera = Camera::Kind::Free;
  double moment = 0;  // shown by --render without --time
  float speed = 6, fieldOfView = 50, nearPlane = 0.1f, farPlane = 200;
  int major = 3, minor = 3;  // version of OpenGL
  glm::vec3 background{0};
};

// One picture that is to be drawn.
struct Frame {
  const Target& canvas;  // bound and cleared when draw() starts; its size is the size of the picture
  int samples;
  glm::mat4 viewFromWorld, clipFromView, clipFromWorld;
  glm::vec3 eye;
  float nearPlane, farPlane;

  glm::ivec2 size() const { return canvas.size(); }
};

// The common part as the example sees it. It lives as long as the OpenGL context.
class Stage {
 public:
  Stage(ShaderLoader loader, unsigned seed) : loader_(std::move(loader)), seed_(seed) {}

  Program& program(std::vector<std::string> files) {
    programs_.push_back(std::make_unique<Program>(std::move(files), loader_));
    return *programs_.back();
  }
  void reloadPrograms() {
    for (const auto& program : programs_) program->reload(loader_);
  }
  unsigned seed() const { return seed_; }
  Camera& camera() { return camera_; }

 private:
  ShaderLoader loader_;
  unsigned seed_;
  Camera camera_;
  std::vector<std::unique_ptr<Program>> programs_;
};

class Example {
 public:
  virtual ~Example() = default;

  // Before there is a window: names the keys and the own options.
  virtual void bind(Controls&, CommandLine&) {}
  // Makes everything that needs OpenGL.
  virtual void load(Stage&) = 0;
  // Moves the scene on. `seconds` is always the same small time, however fast the pictures come.
  virtual void step(double /*seconds*/) {}
  // Corrects the camera after it was moved, for example to keep it above the ground.
  virtual void guide(Camera&) {}
  // Draws one picture. Depth test on, everything else as OpenGL starts.
  virtual void draw(const Frame&) = 0;

  virtual std::string status() const { return {}; }      // added to the line about the mode
  virtual std::string statistics() const { return {}; }  // added to F3

  // Only for Camera::Kind::Own: movement of the mouse in heights of the window, turns of the wheel,
  // and a view given by --camera, by Home or at the start.
  virtual void drag(glm::vec2) {}
  virtual void wheel(float) {}
  virtual void look(const View&) {}
};

// Everything between main() and the example. The result is the exit status.
int run(const About& about, const std::function<std::unique_ptr<Example>()>& make, int argc, char** argv);

template <typename T>
int run(int argc, char** argv) {
  return run(T::about(), [] { return std::make_unique<T>(); }, argc, argv);
}

}  // namespace kit
