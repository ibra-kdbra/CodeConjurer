#version 330 core
uniform mat4 clipFromWorld;
uniform mat3 viewFromWorld;  // turns the normal; the view has no scaling

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
layout(location = 3) in vec3 colour;
out vec3 normal, paint;

void main() {
  normal = viewFromWorld * direction;
  paint = colour;
  gl_Position = clipFromWorld * vec4(position, 1);
}
