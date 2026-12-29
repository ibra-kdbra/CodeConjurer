#version 330 core
uniform mat4 clipFromWorld;
uniform float extent;

layout(location = 0) in vec3 position;
out vec3 place;
out vec2 gridPlace;
out float level;

void main() {
  place = position;
  gridPlace = position.xz + extent * 0.5;
  level = -1.0;  // no ring
  gl_Position = clipFromWorld * vec4(position, 1);
}
