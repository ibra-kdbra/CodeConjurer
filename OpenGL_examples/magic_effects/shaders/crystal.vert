#version 330 core
// Crystals shoot out of the stone, the middle ones first, and stay.
#include "noise.glsl"
uniform mat4 clipFromWorld;
uniform float age;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
out vec3 place, normal, inside;
flat out float kind;

void main() {
  vec3 own = random3(ivec3(gl_InstanceID, 0, 71)), more = random3(ivec3(gl_InstanceID, 1, 71));
  float out_ = sqrt((float(gl_InstanceID) + 0.4) / 46.0);  // evenly over a disc
  float around = 2.399963 * float(gl_InstanceID) + own.x;    // golden angle: no two in one direction
  vec3 root = vec3(cos(around), 0, sin(around)) * out_ * 2.1 + vec3(0, 0.26, 0);

  float since = age - out_ * 1.4 - own.y * 0.3;
  float grown = since <= 0.0 ? 0.0 : 1.0 - exp(-3.5 * since);
  float high = mix(2.5, 0.55, out_) * mix(0.7, 1.15, own.z) * grown;
  float wide = mix(0.21, 0.10, out_) * mix(0.8, 1.2, more.x) * min(grown * 1.6, 1.0);

  // The axis leans outwards; the other two directions follow from it.
  vec3 axis = normalize(vec3(cos(around), 0, sin(around)) * (0.18 + 0.75 * out_ + 0.2 * (more.y - 0.5)) + vec3(0, 1, 0));
  vec3 side = normalize(cross(axis, vec3(0.3, 0.1, 1)));
  vec3 third = cross(side, axis);
  vec3 scaled = position * vec3(wide, high, wide);
  place = root + side * scaled.x + axis * scaled.y + third * scaled.z;
  vec3 n = direction / vec3(max(wide, 1e-4), max(high, 1e-4), max(wide, 1e-4));
  normal = normalize(side * n.x + axis * n.y + third * n.z);
  inside = position;
  kind = more.z;
  gl_Position = clipFromWorld * vec4(place, 1);
}
