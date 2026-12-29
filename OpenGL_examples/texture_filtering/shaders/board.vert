#version 330 core
uniform mat4 clipFromModel;
uniform float repeats;

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 corner;
out vec2 uv;

void main() {
  uv = corner * repeats;
  gl_Position = clipFromModel * vec4(position, 1);
}
