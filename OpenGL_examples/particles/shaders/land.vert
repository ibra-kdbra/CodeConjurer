#version 330 core
uniform mat4 clipFromWorld;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
layout(location = 3) in vec3 colour;
out vec3 place, normal, paint;

void main() {
  place = position;
  normal = direction;
  paint = colour;
  gl_Position = clipFromWorld * vec4(position, 1);
}
