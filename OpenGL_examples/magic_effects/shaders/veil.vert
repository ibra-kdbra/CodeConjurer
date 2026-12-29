#version 330 core
// A thin wall around the figure: 64 sides from two rows of corners.
uniform mat4 clipFromWorld;
out vec2 at;  // angle in turns, height from 0 to 1
out vec3 place, outward;

void main() {
  at = vec2(float(gl_VertexID / 2) / 64.0, gl_VertexID & 1);
  float around = 6.2831853 * float((gl_VertexID / 2) % 64) / 64.0;
  outward = vec3(cos(around), 0, sin(around));
  place = outward * mix(1.05, 0.85, at.y) + vec3(0, 0.30 + 2.6 * at.y, 0);
  gl_Position = clipFromWorld * vec4(place, 1);
}
