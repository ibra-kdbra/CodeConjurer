#version 330 core
uniform mat4 clipFromWorld;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
out vec3 place, normal;

void main() {
  place = position;
  normal = direction;
  gl_Position = clipFromWorld * vec4(position, 1);
}
