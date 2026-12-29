#version 330 core
#include "meadow.glsl"
uniform mat4 clipFromWorld;
layout(location = 0) in vec3 position;
out vec3 place, normal;

void main() {
  vec2 p = position.xz * kSide;
  place = vec3(p.x, groundHeight(p), p.y);
  normal = groundNormal(p);
  gl_Position = clipFromWorld * vec4(place, 1);
}
