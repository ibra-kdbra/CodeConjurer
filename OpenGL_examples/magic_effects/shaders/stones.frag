#version 330 core
uniform vec3 lamp, lampLight;
in vec3 place, normal, paint;
out vec4 light;

void main() {
  vec3 n = normalize(normal), way = lamp - place;
  float near = 1.0 / (0.8 + dot(way, way));
  vec3 moon = vec3(0.10, 0.12, 0.20) * (0.35 + 0.65 * max(dot(n, normalize(vec3(-0.5, 0.8, 0.6))), 0.0));
  // The figure stands inside its lamp; a part of the light comes from all sides.
  light = vec4(paint * (moon + lampLight * near * (0.25 + 0.75 * max(dot(n, normalize(way)), 0.0))), 1);
}
