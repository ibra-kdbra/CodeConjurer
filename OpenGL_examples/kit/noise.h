// Random numbers and smooth noise that are the same on every computer.
#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace kit {

// Mixes the bits of a number (the finaliser of a 64 bit congruential generator).
uint64_t scramble(uint64_t bits);

// A sequence of random numbers. The library distributions differ between compilers, these do not.
class Random {
 public:
  explicit Random(uint64_t seed) : state_(seed) {}
  uint64_t next();
  float in(float least, float most);  // least <= result < most
  int below(int count);
  glm::vec3 direction();  // evenly on the unit sphere

 private:
  uint64_t state_;
};

// Gradient noise: zero at whole coordinates, smooth between them, within -1 and 1.
class Noise {
 public:
  explicit Noise(unsigned seed) : seed_(scramble(seed + 1ull)) {}
  float at(double x, double y) const;
  // Several layers, each with twice the frequency and half the strength; also within -1 and 1.
  float layers(double x, double y, int count) const;

 private:
  uint64_t seed_;
};

}  // namespace kit
