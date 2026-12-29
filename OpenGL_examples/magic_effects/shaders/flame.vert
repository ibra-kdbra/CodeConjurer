#version 330 core
// Flames that rise in a slow whirl. A particle exists only from the moment at which it is born after the start.
#include "noise.glsl"
uniform mat4 clipFromWorld;
uniform vec3 right, up;
uniform float age;
out vec2 corner;
out vec3 tint;

void main() {
  vec3 own = random3(ivec3(gl_InstanceID, 0, 61));
  float life = mix(0.9, 1.9, own.x);
  float lives = age / life - own.y;  // negative: not born yet
  float part = fract(lives);
  vec3 start = random3(ivec3(gl_InstanceID, int(floor(lives)), 62));

  float around = 6.2831853 * start.x + 2.4 * part;
  float wide = 0.85 * sqrt(start.y) * mix(1.0, 0.12, pow(part, 0.7));
  vec3 place = vec3(cos(around) * wide, 0.32 + 3.3 * part * mix(0.6, 1.0, start.z), sin(around) * wide);
  place.xz += 0.25 * part * (vec2(valueNoise(vec3(place.y * 1.5 - age * 3.0, 1, own.z * 2.0)), valueNoise(vec3(place.y * 1.5 - age * 3.0, 9, own.z * 2.0))) - 0.5);

  tint = mix(vec3(1.0, 0.62, 0.20), vec3(0.95, 0.20, 0.03), smoothstep(0.05, 0.55, part));
  tint = lives < 0.0 ? vec3(0) : tint * 0.30 * smoothstep(0.0, 0.08, part) * pow(1.0 - part, 1.3);
  float size = lives < 0.0 ? 0.0 : mix(0.24, 0.06, part);
  corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
  gl_Position = clipFromWorld * vec4(place + (right * corner.x + up * corner.y) * size, 1);
}
