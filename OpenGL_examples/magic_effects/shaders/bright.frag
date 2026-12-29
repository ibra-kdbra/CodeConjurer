#version 330 core
// Keeps what is brighter than a sheet of paper; the limit is soft.
uniform sampler2D picture;
in vec2 uv;
out vec4 light;

void main() {
  vec3 seen = texture(picture, uv).rgb;
  float peak = max(seen.r, max(seen.g, seen.b));
  light = vec4(seen * smoothstep(0.35, 1.1, peak), 1);
}
