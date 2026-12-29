#version 330 core
#include "noise.glsl"
uniform float age;
uniform vec3 eye;
in vec2 at;
in vec3 place, outward;
out vec4 light;

void main() {
  // Tongues that rise; the noise lies on a cylinder, so there is no seam.
  vec3 q = vec3(outward.x * 3.2, at.y * 2.2 - age * 1.5, outward.z * 3.2);
  float tongues = smoothstep(0.35, 0.85, layeredNoise(q, 3) + 0.35 * (1.0 - at.y));
  // Seen from the side the wall is deeper than seen from the front.
  float deep = 1.0 - 0.7 * abs(dot(normalize(outward), normalize(vec3(eye.x - place.x, 0, eye.z - place.z))));
  // Where a pixel is only partly covered, at.y may be a little above 1; a power of a negative number is no number.
  float fade = pow(max(1.0 - at.y, 0.0), 1.6) * smoothstep(0.0, 0.7, age);
  light = vec4(vec3(0.16, 1.0, 0.36) * tongues * fade * deep * 0.9, 0);
}
