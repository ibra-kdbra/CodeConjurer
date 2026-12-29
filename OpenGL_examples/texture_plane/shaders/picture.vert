#version 330 core
uniform mat4 clipFromModel;
uniform float repeats;  // how often the texture fits on the square

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 corner;  // (0, 0) lower left, (1, 1) upper right
out vec2 uv;

void main() {
  uv = corner * repeats;
  gl_Position = clipFromModel * vec4(position, 1);
}
