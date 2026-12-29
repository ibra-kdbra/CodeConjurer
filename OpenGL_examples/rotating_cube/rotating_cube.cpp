// A cube that turns: matrices for the movement, a depth buffer for what is in front.
#include <glm/gtc/matrix_transform.hpp>

#include "kit/example.h"

namespace {

constexpr float kTurnSeconds = 12;

class RotatingCube : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"rotating_cube", "a cube with six colours turning above a square"};
    about.view = {{0, 3.2f, 6}, {0, 0.9f, 0}};
    about.camera = kit::Camera::Kind::Orbit;
    about.moment = 1.3;
    about.background = {0.80f, 0.86f, 0.90f};
    return about;
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"solid.vert", "solid.frag"});

    kit::MeshData cube = kit::box(glm::vec3(1.8f));
    const glm::vec3 paints[6] = {{0.90f, 0.33f, 0.24f}, {0.98f, 0.77f, 0.18f}, {0.28f, 0.65f, 0.42f},
                                 {0.16f, 0.45f, 0.72f}, {0.55f, 0.32f, 0.64f}, {0.95f, 0.95f, 0.92f}};
    // A box has four corners for each side, so each side can have its own colour.
    for (size_t i = 0; i < cube.vertices.size(); ++i) cube.vertices[i].colour = paints[i / 4];
    cube_ = kit::Mesh(cube);

    kit::MeshData ground = kit::plane(6, 6);
    const glm::vec3 corners[4] = {{0.20f, 0.30f, 0.36f}, {0.36f, 0.50f, 0.52f}, {0.50f, 0.62f, 0.58f}, {0.30f, 0.40f, 0.48f}};
    for (size_t i = 0; i < ground.vertices.size(); ++i) ground.vertices[i].colour = corners[i];
    ground_ = kit::Mesh(ground);
  }

  void step(double seconds) override { turn_ += float(seconds) / kTurnSeconds; }

  void draw(const kit::Frame& frame) override {
    program_->set("clipFromModel", frame.clipFromWorld);
    ground_.draw(*program_);

    // Read from right to left: turn the cube around its own axis, then lift it, then look at it.
    const glm::mat4 lift = glm::translate(glm::mat4(1), glm::vec3(0, 1.7f, 0));
    const glm::mat4 turn = glm::rotate(glm::mat4(1), turn_ * glm::two_pi<float>(), glm::normalize(glm::vec3(0.3f, 1, 0.1f)));
    program_->set("clipFromModel", frame.clipFromWorld * lift * turn);
    cube_.draw(*program_);
  }

 private:
  kit::Program* program_ = nullptr;
  kit::Mesh cube_, ground_;
  float turn_ = 0;  // 1 is a whole turn
};

}  // namespace

int main(int argc, char** argv) { return kit::run<RotatingCube>(argc, argv); }
