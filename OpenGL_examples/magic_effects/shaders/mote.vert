#version 330 core
// Small lights that climb around the figure in a spiral.
#include "noise.glsl"
uniform mat4 clipFromWorld;
uniform vec3 right, up;
uniform float age;
out vec2 corner;
out vec3 tint;

void main() {
  vec3 own = random3(ivec3(gl_InstanceID, 0, 91));
  float life = mix(1.6, 3.2, own.x);
  float lives = age / life - own.y;
  float part = fract(lives);
  vec3 start = random3(ivec3(gl_InstanceID, int(floor(lives)), 92));
  float around = 6.2831853 * start.x + (1.2 + start.z) * part;
  float wide = mix(0.45, 1.25, start.y);
  vec3 place = vec3(cos(around) * wide, 0.3 + 3.0 * part, sin(around) * wide);
  float size = lives < 0.0 ? 0.0 : mix(0.025, 0.055, own.z) * sin(3.14159 * part);
  tint = mix(vec3(0.25, 1.0, 0.45), vec3(0.85, 1.0, 0.55), start.z) * 1.8;
  corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
  gl_Position = clipFromWorld * vec4(place + (right * corner.x + up * corner.y) * size, 1);
}
