#version 330 core
in vec2 corner;
in vec3 light;
out vec4 colour;

void main() {
  float near = max(1.0 - dot(corner, corner), 0.0);
  colour = vec4(light * near * near, 1);
}
