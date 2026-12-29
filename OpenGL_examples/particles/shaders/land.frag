#version 330 core
#include "firelight.glsl"
uniform vec3 eye, haze;

in vec3 place, normal, paint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  vec3 toFire = normalize(vec3(0, 1, 0) - place);
  vec3 moon = vec3(0.10, 0.13, 0.22) * (0.45 + 0.55 * max(dot(n, normalize(vec3(-0.4, 1.0, 0.5))), 0.0));
  vec3 light = paint * (moon + firelight(place) * max(dot(n, toFire) * 0.85 + 0.15, 0.0));
  light = pow(light / (1.0 + 0.35 * light), vec3(1.0 / 2.2));
  colour = vec4(mix(light, haze, smoothstep(8.0, 34.0, distance(eye, place))), 1);
}
