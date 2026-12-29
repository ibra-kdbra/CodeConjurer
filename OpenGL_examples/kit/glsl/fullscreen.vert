#version 330 core
// One triangle that is larger than the picture: corners (-1,-1), (3,-1), (-1,3).
out vec2 uv;  // 0 to 1 inside the picture

void main() {
  vec2 corner = vec2(gl_VertexID == 1 ? 2 : 0, gl_VertexID == 2 ? 2 : 0);
  uv = corner;
  gl_Position = vec4(corner * 2.0 - 1.0, 0, 1);
}
