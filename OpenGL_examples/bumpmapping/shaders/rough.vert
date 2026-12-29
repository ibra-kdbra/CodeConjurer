#version 330 core
uniform mat4 clipFromWorld;

layout(location = 0) in vec3 position;
out vec3 place;

void main() {
  place = position;
  gl_Position = clipFromWorld * vec4(position, 1);
}
