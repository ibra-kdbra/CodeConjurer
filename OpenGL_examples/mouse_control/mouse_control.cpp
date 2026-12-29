// Two angles and a distance, changed by the mouse, are enough for a camera around an object.
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"
#include "turntable.h"

namespace {

class MouseControl : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"mouse_control", "drag with the left button to turn around the scene"};
    about.view = {{5, 4, 6}, {0, 0.8f, 0}};
    about.camera = kit::Camera::Kind::Own;
    about.background = {0.80f, 0.86f, 0.90f};
    return about;
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"solid.vert", "solid.frag"});
    kit::MeshData scene;
    scene.add(kit::plane(7, 7), glm::vec3(0), {0.42f, 0.55f, 0.56f});
    // A cube that differs on every side, so that the way around it can be seen.
    kit::MeshData cube = kit::box(glm::vec3(2));
    scene.add(cube, glm::vec3(0, 1.0f, 0), {0.93f, 0.70f, 0.30f});
    scene.add(kit::box({0.7f, 0.7f, 0.7f}), glm::vec3(1.2f, 0.9f, 0), {0.80f, 0.30f, 0.26f});    // right
    scene.add(kit::sphere(0.5f, 32, 16), glm::vec3(0, 1.0f, 1.1f), {0.24f, 0.50f, 0.74f});       // front
    scene.add(kit::cone(0.6f, 0, 1.2f, 32), glm::vec3(0, 2.0f, 0), {0.36f, 0.62f, 0.38f});       // top
    scene.add(kit::cone(0.35f, 0.35f, 0.5f, 6),
              glm::rotate(glm::translate(glm::mat4(1), glm::vec3(-0.9f, 1, 0)), glm::radians(90.0f), glm::vec3(0, 0, 1)),
              {0.60f, 0.40f, 0.66f});  // left
    scene_ = kit::Mesh(scene);
  }

  void look(const kit::View& view) override { table_.lookFrom(view.eye); }
  void drag(glm::vec2 way) override { table_.drag(way); }
  void wheel(float turns) override { table_.wheel(turns); }
  void guide(kit::Camera& camera) override { camera.look({table_.eye(), table_.centre()}); }

  void draw(const kit::Frame& frame) override {
    program_->set("clipFromWorld", frame.clipFromWorld);
    scene_.draw(*program_);
  }

 private:
  Turntable table_{about().view.target};
  kit::Program* program_ = nullptr;
  kit::Mesh scene_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<MouseControl>(argc, argv); }
