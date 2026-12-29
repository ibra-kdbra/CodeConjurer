#version 330 core
#include "waves.glsl"
uniform mat4 clipFromWorld;

layout(location = 0) in vec3 position;
out vec3 place;
out vec4 seenAt;  // place in the picture, before the division

void main() {
  place = vec3(position.x, waterHeight(position.xz), position.z);
  seenAt = clipFromWorld * vec4(place, 1);
  gl_Position = seenAt;
}
