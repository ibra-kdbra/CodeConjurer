#version 330 core
#include "noise.glsl"
uniform vec3 eye;
uniform float age;
in vec3 place, normal, inside;
flat in float kind;
out vec4 light;

void main() {
  vec3 n = normalize(normal), toEye = normalize(eye - place), toMoon = normalize(vec3(-0.5, 0.8, 0.6));
  float edge = pow(1.0 - max(dot(n, toEye), 0.0), 3.0);
  vec3 body = mix(vec3(0.05, 0.16, 0.34), vec3(0.30, 0.62, 0.90), inside.y * 0.8 + 0.2 * kind);
  vec3 sum = body * (0.35 + 0.65 * max(dot(n, toMoon), 0.0)) + vec3(0.45, 0.75, 1.0) * edge * 0.7;
  sum += vec3(0.8, 0.95, 1.0) * pow(max(dot(n, normalize(toMoon + toEye)), 0.0), 60.0);
  // Tiny faces inside the ice flash up one after the other.
  ivec3 cell = ivec3(floor(place * 17.0));
  float moment = fract(age * 0.45 + random1(cell));
  float centre = 1.0 - smoothstep(0.0, 0.42, distance(place * 17.0, vec3(cell) + 0.5));
  sum += vec3(1.6, 1.9, 2.2) * centre * step(0.72, random1(cell + 5)) * smoothstep(0.06, 0.0, abs(moment - 0.5));
  light = vec4(sum, 1);
}
