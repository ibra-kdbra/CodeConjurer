#version 330 core
// A flake falls, lies on the ground for a moment, and starts again above another place.
#include "noise.glsl"
uniform mat4 clipFromWorld;
uniform float time;
uniform vec3 right, up;  // directions of the picture, so that every flake faces the eye

out vec2 corner;
out vec3 place;  // of the middle of the flake

const float kTop = 9.0, kSide = 24.0, kLying = 1.5;  // seconds on the ground

void main() {
  vec3 own = random3(ivec3(gl_InstanceID, 0, 31));
  float speed = mix(0.7, 1.4, own.x);             // units per second
  float life = kTop / speed + kLying;             // seconds
  float lives = time / life + own.y;              // each flake is at another moment of its life
  float age = fract(lives) * life;
  vec3 start = random3(ivec3(gl_InstanceID, int(floor(lives)), 32));

  float fallen = min(age * speed, kTop);
  place = vec3((start.x - 0.5) * kSide, kTop - fallen, (start.y - 0.5) * kSide);
  // Air moves it to and fro; all of this is a function of the fallen height, so it stops on the ground.
  place.x += 0.25 * sin(fallen * 1.7 + 6.28 * start.z) + 0.12 * fallen;
  place.z += 0.25 * cos(fallen * 1.3 + 6.28 * own.z);

  float size = mix(0.018, 0.036, own.z) * smoothstep(life, life - 0.5, age);
  corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
  gl_Position = clipFromWorld * vec4(place + (right * corner.x + up * corner.y) * size, 1);
}
