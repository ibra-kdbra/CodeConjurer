#version 330 core
in vec2 corner;
in vec3 tint;
out vec4 light;

void main() {
  float near = max(1.0 - dot(corner, corner), 0.0);
  light = vec4(tint * near * near, 0);
}
