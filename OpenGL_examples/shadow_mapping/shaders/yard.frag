#version 330 core
#include "shadow.glsl"
uniform vec3 eye, toLight, haze;

in vec3 place, normal, paint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  float facing = max(dot(n, toLight), 0.0);
  float sun = facing > 0.0 ? facing * lightReaches(place, n) : 0.0;
  vec3 light = paint * (mix(vec3(0.16, 0.15, 0.14), vec3(0.24, 0.28, 0.34), 0.5 + 0.5 * n.y) + vec3(1.05, 0.98, 0.86) * sun);
  float far = smoothstep(18.0, 60.0, distance(eye, place));
  colour = vec4(mix(pow(light, vec3(1.0 / 2.2)), haze, far), 1);
}
