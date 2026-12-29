// What keys and mouse do to the view, without a window, so that it can be tested.
#pragma once

#include <algorithm>
#include <cmath>

#include "lanthorn/math.h"

namespace lanthorn::app {

struct Walk {
  Vec3 position;
  float yaw = 0;
  float pitch = 0;
  float speed = 5;  // units per second

  // Mouse movement in pixels, 0.1 degree each.
  void look(float right, float down) {
    yaw = std::fmod(yaw + right * 0.1F, 360.0F);
    pitch = clamp(pitch + down * 0.1F, -90, 90);
  }
  // `ahead`, `side` and `up` are -1, 0 or 1. A long pause counts as a tenth of a second.
  void move(int ahead, int side, int up, bool fast, float seconds, const Box& limits) {
    const Quat turn = Quat::angles(yaw, pitch);
    Vec3 way = turn * Vec3{static_cast<float>(side), 0, static_cast<float>(ahead)} + Vec3{0, static_cast<float>(up), 0};
    way = normalize(way);  // diagonal is not faster
    position += way * (speed * (fast ? 10.0F : 1.0F) * clamp(seconds, 0, 0.1F));
    if (!limits.empty()) position = smaller(larger(position, limits.low), limits.high);
  }
  Quat rotation() const { return Quat::angles(yaw, pitch); }
};

}  // namespace lanthorn::app
