#version 330 core
#include "firelight.glsl"
in vec2 corner;
in vec3 place;
out vec4 colour;

void main() {
  float d = length(corner);
  if (d > 1.0) discard;
  vec3 light = vec3(0.20, 0.24, 0.34) + firelight(place) * 0.5;
  colour = vec4(pow(min(light, 1.0), vec3(1.0 / 2.2)), 1.0 - d * d * 0.5);
}
