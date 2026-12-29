// The path of a flash: a line that is broken in the middle again and again, with branches.
#pragma once
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <vector>

#include "kit/noise.h"

constexpr float kGround = 0.32f;  // height of the stone

struct Spark {
  glm::vec3 from, to;
  float width;
  float light;  // 1 for the main path, less for branches
};

// When strike number `number` happens. About one second lies between two strikes, never the same time.
inline float strikeMoment(int number, unsigned seed) {
  kit::Random random(kit::scramble(seed) + uint64_t(number) * 2);
  return float(number) + random.in(0.0f, 0.45f);
}

inline void addPath(std::vector<Spark>& sparks, kit::Random& random, glm::vec3 from, glm::vec3 to, float bend, float width,
                    float light, int depth) {
  if (depth == 0) {
    sparks.push_back({from, to, width, light});
    return;
  }
  // The middle moves to the side by a part of the length; both halves are treated in the same way.
  const float length = glm::length(to - from);
  const glm::vec3 middle = glm::mix(from, to, random.in(0.4f, 0.6f)) + random.direction() * length * bend;
  addPath(sparks, random, from, middle, bend, width, light, depth - 1);
  addPath(sparks, random, middle, to, bend, width, light, depth - 1);
  if (light > 0.3f && random.in(0, 1) < 0.34f) {
    const glm::vec3 side = glm::normalize((to - from) / length + random.direction() * 0.7f);
    glm::vec3 end = middle + side * length * random.in(0.5f, 0.9f);
    end.y = std::max(end.y, kGround);  // branches end at the stone as well
    addPath(sparks, random, middle, end, bend, width * 0.55f, light * 0.5f, depth - 1);
  }
}

inline std::vector<Spark> strike(int number, unsigned seed) {
  kit::Random random(kit::scramble(seed) + uint64_t(number) * 2 + 1);
  std::vector<Spark> sparks;
  const float around = random.in(0, 6.2831853f);
  const glm::vec3 ground(random.in(0, 1.3f) * std::cos(around), kGround, random.in(0, 1.3f) * std::sin(around));
  const glm::vec3 sky(random.in(-1.5f, 1.5f), 7.5f, random.in(-1.5f, 1.5f));
  addPath(sparks, random, sky, ground, 0.13f, 0.055f, 1, 6);
  return sparks;
}
