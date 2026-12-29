#version 330 core
uniform mat4 clipFromWorld;
uniform vec3 paint;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
layout(location = 3) in vec3 colour;
out vec3 place, normal, tint;

void main() {
  place = position;
  normal = direction;
  tint = colour * paint;
  gl_Position = clipFromWorld * vec4(position, 1);
}
