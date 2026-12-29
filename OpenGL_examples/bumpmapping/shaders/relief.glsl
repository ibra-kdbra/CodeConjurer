// Height above the square, in units, for a place on it.
#include "noise.glsl"
uniform int relief;

// Gradient noise: every corner of a grid has a direction in which the ground rises; the four slopes
// around a place are blended. -1 to 1.
float slopeAt(ivec2 corner, vec2 way) {
  float angle = 6.2831853 * random1(ivec3(corner, 3));
  return dot(vec2(cos(angle), sin(angle)), way);
}

float gradientNoise(vec2 p) {
  ivec2 cell = ivec2(floor(p));
  vec2 part = p - floor(p);
  vec2 t = part * part * part * (part * (part * 6.0 - 15.0) + 10.0);
  float low = mix(slopeAt(cell, part), slopeAt(cell + ivec2(1, 0), part - vec2(1, 0)), t.x);
  float high = mix(slopeAt(cell + ivec2(0, 1), part - vec2(0, 1)), slopeAt(cell + ivec2(1, 1), part - vec2(1, 1)), t.x);
  return 1.414 * mix(low, high, t.y);
}

// Cell noise: one stone in every cell of a grid; the result is the distance to the nearest one.
float cellNoise(vec2 p) {
  ivec2 cell = ivec2(floor(p));
  float nearest = 8.0;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
      ivec2 other = cell + ivec2(x, y);
      vec2 stone = vec2(other) + 0.5 + 0.8 * (random3(ivec3(other, 5)).xy - 0.5);
      nearest = min(nearest, distance(p, stone));
    }
  return nearest;
}

float heightAt(vec2 p) {
  if (relief == 0) return 0.13 * gradientNoise(p * 1.7) + 0.06 * gradientNoise(p * 4.1) + 0.02 * gradientNoise(p * 9.7);
  float d = cellNoise(p * 2.2);
  return 0.24 * sqrt(max(1.0 - d * d * 1.1, 0.0)) - 0.12;
}
