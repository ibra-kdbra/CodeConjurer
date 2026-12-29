#version 330 core
// How much the brightness changes from left to right and from bottom to top (Sobel's weights).
uniform sampler2D picture;
uniform vec2 pixel;
in vec2 uv;
out vec4 colour;

float bright(int x, int y) { return dot(texture(picture, uv + pixel * vec2(x, y)).rgb, vec3(0.30, 0.59, 0.11)); }

void main() {
  float across = bright(1, -1) + 2.0 * bright(1, 0) + bright(1, 1) - bright(-1, -1) - 2.0 * bright(-1, 0) - bright(-1, 1);
  float upward = bright(-1, 1) + 2.0 * bright(0, 1) + bright(1, 1) - bright(-1, -1) - 2.0 * bright(0, -1) - bright(1, -1);
  colour = vec4(vec3(smoothstep(0.08, 0.8, length(vec2(across, upward)))), 1);
}
