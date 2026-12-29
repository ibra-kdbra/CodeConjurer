#version 330 core
// One point for each blade; only its number matters.
flat out int blade;

void main() {
  blade = gl_VertexID;
  gl_Position = vec4(0, 0, 0, 1);
}
