// A camera on the surface of a sphere around the middle of the scene.
#pragma once
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

class Turntable {
 public:
  static constexpr float kSteepest = 89;  // degrees; at 90 "up" would lose its meaning
  static constexpr float kNearest = 3, kFarthest = 25;

  explicit Turntable(glm::vec3 centre) : centre_(centre) {}

  void lookFrom(const glm::vec3& eye) {
    const glm::vec3 arm = eye - centre_;
    distance_ = std::clamp(glm::length(arm), kNearest, kFarthest);
    height_ = std::clamp(glm::degrees(std::asin(std::clamp(arm.y / std::max(glm::length(arm), 1e-6f), -1.0f, 1.0f))),
                         -kSteepest, kSteepest);
    around_ = glm::degrees(std::atan2(arm.x, arm.z));
  }

  // `way` is the movement of the mouse in heights of the window: one height is half a turn.
  void drag(glm::vec2 way) {
    around_ = std::remainder(around_ - way.x * 180, 360.0f);
    height_ = std::clamp(height_ - way.y * 180, -kSteepest, kSteepest);
  }

  void wheel(float turns) { distance_ = std::clamp(distance_ * std::pow(0.9f, turns), kNearest, kFarthest); }

  glm::vec3 eye() const {
    const float around = glm::radians(around_), height = glm::radians(height_);
    return centre_ + distance_ * glm::vec3(std::sin(around) * std::cos(height), std::sin(height),
                                           std::cos(around) * std::cos(height));
  }
  glm::vec3 centre() const { return centre_; }

 private:
  glm::vec3 centre_;
  float around_ = 0, height_ = 20, distance_ = 8;
};
