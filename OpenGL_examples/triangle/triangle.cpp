// The smallest complete picture: three corners, two shaders, one draw call.
#include <memory>

#include "kit/example.h"

namespace {

class Triangle : public kit::Example {
 public:
  static kit::About about() {
    kit::About about{"triangle", "one triangle whose corner colours blend into each other"};
    about.view = {{0, 0, 2.4f}, {0, 0, 0}};
    about.camera = kit::Camera::Kind::Orbit;
    about.background = {0.08f, 0.09f, 0.11f};
    return about;
  }

  void load(kit::Stage& stage) override {
    program_ = &stage.program({"triangle.vert", "triangle.frag"});

    // Five numbers for each corner: place (x, y) and colour (red, green, blue).
    // The corners run counter-clockwise; they lie on a circle around the origin.
    const std::vector<float> corners = {
        0.000f,  0.8f,  1, 0, 0,  //
        -0.693f, -0.4f, 0, 1, 0,  //
        0.693f,  -0.4f, 0, 0, 1,
    };
    const GLsizei stride = 5 * sizeof(float);

    // The vertex array remembers from which buffer, and how, the inputs of the shader are read.
    corners_ = kit::VertexArray::make();
    memory_ = kit::Buffer(GL_ARRAY_BUFFER);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(corners.size() * sizeof(float)), corners.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(2 * sizeof(float)));
    glBindVertexArray(0);
  }

  void draw(const kit::Frame& frame) override {
    program_->set("clipFromWorld", frame.clipFromWorld);
    corners_.bind();
    program_->prepare();
    glDrawArrays(GL_TRIANGLES, 0, 3);
  }

 private:
  kit::Program* program_ = nullptr;
  kit::VertexArray corners_;
  kit::Buffer memory_;
};

}  // namespace

int main(int argc, char** argv) { return kit::run<Triangle>(argc, argv); }
