#version 330 core
#include "density.glsl"
uniform vec3 shade;  // light of the sky, which also reaches the places without sun
in vec3 place, normal, paint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  float facing = max(dot(n, toSun), 0.0);
  vec3 sun = facing > 0.0 ? sunlight * facing * sunReaches(place) : vec3(0);
  vec3 light = paint * (sun + shade * (0.75 + 0.25 * n.y));
  float far = 1.0 - exp(-max(distance(eye, place) - 40.0, 0.0) * 0.0032);
  colour = vec4(mix(onScreen(light), onScreen(horizon), far), 1);
}
