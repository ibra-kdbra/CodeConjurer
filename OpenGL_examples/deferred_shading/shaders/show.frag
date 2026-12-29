#version 330 core
#include "display.glsl"
uniform sampler2D light, positions, normals, colours, depths;
uniform vec2 limits;  // near and far plane
uniform int shown;
in vec2 uv;
out vec4 colour;

void main() {
  vec4 normal = texture(normals, uv);
  bool empty = normal.w < 0.5;
  if (shown == 0) {
    colour = vec4(forScreen(compress(texture(light, uv).rgb * 1.3)), 1);
  } else if (empty) {
    colour = vec4(0, 0, 0, 1);
  } else if (shown == 1) {
    // Scaled so that the whole hall fits between 0 and 1.
    colour = vec4(texture(positions, uv).xyz * vec3(0.045, 0.24, 0.045) + vec3(0.5, 0.05, 0.5), 1);
  } else if (shown == 2) {
    colour = vec4(normal.xyz * 0.5 + 0.5, 1);
  } else if (shown == 3) {
    colour = vec4(texture(colours, uv).rgb, 1);
  } else {
    // The stored depth is squeezed: nearly all values lie close to 1. This is the distance again.
    float z = texture(depths, uv).r * 2.0 - 1.0;
    float far = 2.0 * limits.x * limits.y / (limits.y + limits.x - z * (limits.y - limits.x));
    colour = vec4(vec3(exp(-far * 0.09)), 1);
  }
}
