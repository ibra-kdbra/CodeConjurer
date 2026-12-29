#version 330 core
// A rectangle from its lower left corner and its size, both in clip coordinates.
uniform vec2 corner, extent;
out vec2 uv;

void main() {
  uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  gl_Position = vec4(corner + uv * extent, 0, 1);
}
