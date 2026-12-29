#version 330 core
uniform float flash;
in float across, strength;
out vec4 light;

void main() {
  float near = 1.0 - abs(across);
  vec3 tint = mix(vec3(0.30, 0.36, 1.0), vec3(1.0), near * near);
  light = vec4(tint * near * strength * flash * 7.0, 0);
}
