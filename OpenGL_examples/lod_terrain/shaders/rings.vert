#version 330 core
uniform mat4 clipFromWorld;
uniform sampler2D heights;  // one value for each unit
uniform vec2 centre;        // of the rings
uniform float extent;

layout(location = 0) in vec3 corner;  // x, z, size of the cells of its ring
out vec3 place;
out vec2 gridPlace;
out float level;

const float kSlideFrom = 18.0, kSlideTo = 29.5;  // as in rings.h

// Towards the border of a ring every second corner slides onto its neighbour (Rings::settle).
vec2 settle() {
  vec2 away = abs(corner.xy - centre) / corner.z;
  float slide = clamp((max(away.x, away.y) - kSlideFrom) / (kSlideTo - kSlideFrom), 0.0, 1.0);
  vec2 odd = mod(corner.xy / corner.z, 2.0);
  return clamp(corner.xy - odd * corner.z * slide, vec2(0), vec2(extent));
}

// Height on the triangles of the finest grid, also between its points: a corner that slides stays on the ground.
float groundHeight(vec2 p) {
  ivec2 cell = min(ivec2(p), ivec2(extent) - 1);
  vec2 part = p - vec2(cell);
  float a = texelFetch(heights, cell, 0).r, d = texelFetch(heights, cell + ivec2(1, 1), 0).r;
  if (part.x >= part.y) {
    float b = texelFetch(heights, cell + ivec2(1, 0), 0).r;
    return a + part.x * (b - a) + part.y * (d - b);
  }
  float c = texelFetch(heights, cell + ivec2(0, 1), 0).r;
  return a + part.y * (c - a) + part.x * (d - c);
}

void main() {
  gridPlace = settle();
  level = log2(corner.z);
  place = vec3(gridPlace.x - extent * 0.5, groundHeight(gridPlace), gridPlace.y - extent * 0.5);
  gl_Position = clipFromWorld * vec4(place, 1);
}
