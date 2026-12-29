#version 330 core
uniform mat4 clipFromWorld;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 3) in vec3 paint;
out vec3 tint;

void main() {
  // A fixed brightness for each direction keeps the sides apart.
  tint = paint * (0.72 + dot(normal, vec3(0.16, 0.24, 0.10)));
  gl_Position = clipFromWorld * vec4(position, 1);
}
