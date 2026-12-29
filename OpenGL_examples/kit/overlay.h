// Text on top of the finished picture of a window.
#pragma once
#include <string>

#include "kit/example.h"

namespace kit {

class Overlay {
 public:
  explicit Overlay(Stage& stage) : program_(stage.program({"overlay.vert", "overlay.frag"})) {}

  enum class Place { Below, Above };
  // Draws the lines on a dark strip into the framebuffer that is bound.
  void draw(glm::ivec2 size, Place place, const std::string& text);

 private:
  struct Panel {
    std::string text;
    float height = 0;
    Texture texture;
    glm::vec2 size{0};
  };
  Program& program_;
  Panel panels_[2];
};

}  // namespace kit
