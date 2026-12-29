#version 330 core
uniform mat4 clipFromModel;  // from the coordinates of the mesh directly to those of the picture

layout(location = 0) in vec3 position;
layout(location = 3) in vec3 paint;
out vec3 tint;

void main() {
  tint = paint;
  gl_Position = clipFromModel * vec4(position, 1);
}
