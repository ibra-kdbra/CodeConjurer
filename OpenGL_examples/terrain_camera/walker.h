// Keeps a camera on the ground of a height grid.
#pragma once
#include <algorithm>

#include "kit/camera.h"
#include "kit/heightgrid.h"

struct Walker {
  static constexpr float kEyeHeight = 0.5f;
  static constexpr float kFromBorder = 2;  // the wall cannot be reached, so it cannot be crossed

  bool walking = false;
  float flySpeed = 45, walkSpeed = 7;

  void guide(kit::Camera& camera, const kit::HeightGrid& ground) const {
    camera.level = walking;
    camera.speed = walking ? walkSpeed : flySpeed;
    if (!walking) return;
    const glm::vec2 most = ground.halfSize() - kFromBorder;
    glm::vec3 eye = camera.eye();
    eye.x = std::clamp(eye.x, -most.x, most.x);
    eye.z = std::clamp(eye.z, -most.y, most.y);
    eye.y = ground.at(eye.x, eye.z) + kEyeHeight;
    camera.place(eye);
  }
};
