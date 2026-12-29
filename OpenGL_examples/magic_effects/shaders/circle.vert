#version 330 core
uniform mat4 clipFromWorld;
layout(location = 0) in vec3 position;
out vec2 p;  // on the stone; the rim of the circle is at 1

void main() {
  p = position.xz * 1.04;
  gl_Position = clipFromWorld * vec4(position.x * 2.75, 0.32, position.z * 2.75, 1);
}
