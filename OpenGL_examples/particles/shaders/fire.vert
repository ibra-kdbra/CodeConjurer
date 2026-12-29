#version 330 core
#include "noise.glsl"
uniform mat4 clipFromWorld;
uniform float time, glow;
uniform vec3 right, up;

out vec2 corner;
out vec3 light;

void main() {
  vec3 own = random3(ivec3(gl_InstanceID, 0, 51));
  float life = mix(0.8, 1.7, own.x);  // seconds
  float lives = time / life + own.y;
  float age = fract(lives);           // 0 at the logs, 1 at the end
  vec3 start = random3(ivec3(gl_InstanceID, int(floor(lives)), 52));

  // Hot air pulls the flames together: wide at the bottom, a point at the top.
  float around = 6.2831853 * start.x + 1.5 * age * (own.z - 0.5);
  float wide = 0.62 * sqrt(start.y) * pow(1.0 - age, 1.3) + 0.03;
  float high = 0.15 + 2.9 * age * mix(0.55, 1.0, start.z) * (1.15 - 0.5 * sqrt(start.y));
  vec3 place = vec3(cos(around) * wide, high, sin(around) * wide);
  place.x += 0.16 * high * (valueNoise(vec3(0.0, high * 1.2 - time * 2.6, 3.0)) - 0.5);
  place.z += 0.16 * high * (valueNoise(vec3(7.0, high * 1.2 - time * 2.6, 3.0)) - 0.5);

  // From nearly white over yellow and orange to a dark red.
  vec3 tint = mix(vec3(1.0, 0.78, 0.38), vec3(1.0, 0.36, 0.07), smoothstep(0.0, 0.35, age));
  tint = mix(tint, vec3(0.45, 0.06, 0.02), smoothstep(0.35, 0.95, age));
  light = tint * glow * smoothstep(0.0, 0.06, age) * (1.0 - age);

  float size = 0.20 * (1.0 - 0.65 * age);
  corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
  gl_Position = clipFromWorld * vec4(place + (right * corner.x + up * corner.y) * size, 1);
}
