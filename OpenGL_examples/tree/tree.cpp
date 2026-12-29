// A tree from a few rules and a random number; every R gives another one.
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "growth.h"
#include "kit/example.h"

namespace {

class TreeExample : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"tree", "a tree that grows by rules, with leaves in the wind"};
    about.view = {{0, 2.8f, 11.0f}, {0, 3.4f, 0}};
    about.background = {0.72f, 0.84f, 0.93f};
    about.moment = 1;
    return about;
  }

  void bind(kit::Controls& controls, kit::CommandLine&) override {
    controls.action('R', "Tree", "new tree", [this] { grow(seed_ + 1); });
  }

  void load(kit::Stage& stage) override {
    wood_ = &stage.program({"wood.vert", "sunny.frag"});
    foliage_ = &stage.program({"leaf.vert", "sunny.frag"});
    ground_ = kit::Mesh(kit::plane(200, 200));

    // A leaf is a rhombus that is bent along its middle: stem, two sides, tip.
    leafArray_ = kit::VertexArray::make();
    leafCorners_ = kit::Buffer(GL_ARRAY_BUFFER);
    leafCorners_.fill(std::vector<glm::vec3>{{0, 0, 0}, {-0.34f, 0.10f, 0.45f}, {0.34f, 0.10f, 0.45f}, {0, 0, 1}});
    leafArray_.floats(leafCorners_, 0, 3, sizeof(glm::vec3), 0);
    leafPlaces_ = kit::Buffer(GL_ARRAY_BUFFER);
    leafArray_.floats(leafPlaces_, 4, 3, sizeof(Leaf), offsetof(Leaf, place), true);
    leafArray_.floats(leafPlaces_, 5, 3, sizeof(Leaf), offsetof(Leaf, direction), true);
    leafArray_.floats(leafPlaces_, 6, 2, sizeof(Leaf), offsetof(Leaf, size), true);  // size and moment
    glBindVertexArray(0);
    grow(stage.seed());
  }

  void step(double seconds) override { time_ += seconds; }

  void draw(const kit::Frame& frame) override {
    const glm::vec3 toSun = glm::normalize(glm::vec3(-0.55f, 1.0f, 0.5f));
    // Everything is drawn twice: once as it is, and once pressed flat onto the ground along the light.
    glm::mat4 flat(1);
    flat[1] = glm::vec4(-toSun.x / toSun.y, 0, -toSun.z / toSun.y, 0);
    flat[3] = glm::vec4(0, 0.01f, 0, 1);

    for (kit::Program* program : {wood_, foliage_})
      program->set("toSun", toSun).set("eye", frame.eye).set("haze", about().background);
    wood_->set("clipFromWorld", frame.clipFromWorld).set("shadow", false).set("paint", glm::vec3(0.42f, 0.52f, 0.24f));
    ground_.draw(*wood_);
    foliage_->set("time", float(time_)).set("season", season_);
    for (const bool shadow : {true, false}) {
      const glm::mat4 clip = shadow ? frame.clipFromWorld * flat : frame.clipFromWorld;
      wood_->set("clipFromWorld", clip).set("shadow", shadow).set("paint", glm::vec3(1));
      branches_.draw(*wood_);
      foliage_->set("clipFromWorld", clip).set("shadow", shadow);
      leafArray_.bind();
      foliage_->prepare();
      glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, leaves_);
    }
  }

  std::string status() const override { return "seed " + std::to_string(seed_); }
  std::string statistics() const override {
    return std::to_string(branches_.triangles()) + " triangles of wood, " + std::to_string(leaves_) + " leaves";
  }

 private:
  void grow(unsigned seed) {
    seed_ = seed;
    const Tree tree = Growth(seed).grow();
    branches_ = kit::Mesh(bark(tree));
    leafPlaces_.fill(tree.leaves);
    leaves_ = GLsizei(tree.leaves.size());
    season_ = kit::Random(seed ^ 0x5eedu).in(0, 1);
  }

  unsigned seed_ = 1;
  double time_ = 0;  // a float would stand still after a day and a half
  float season_ = 0;
  GLsizei leaves_ = 0;
  kit::Program *wood_ = nullptr, *foliage_ = nullptr;
  kit::Mesh ground_, branches_;
  kit::VertexArray leafArray_;
  kit::Buffer leafCorners_, leafPlaces_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<TreeExample>(argc, argv); }
