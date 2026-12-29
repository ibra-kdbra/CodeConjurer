#version 330 core
// Runs once for each corner.
uniform mat4 clipFromWorld;  // puts the corner where the camera sees it

layout(location = 0) in vec2 place;
layout(location = 1) in vec3 paint;
out vec3 blended;

void main() {
  blended = paint;
  gl_Position = clipFromWorld * vec4(place, 0, 1);
}
