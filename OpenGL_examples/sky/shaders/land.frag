#version 330 core
#include "colours.glsl"
uniform vec3 eye;

in vec3 place, normal, paint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  // The shadowed side is lit by the sky, and that has the colour of the sky overhead and at the horizon.
  vec3 above = skyLight(vec3(0, 1, 0)), around = skyLight(normalize(vec3(n.x, 0.12, n.z)));
  vec3 light = paint * (sunlight() * max(dot(n, toSun), 0.0) + mix(around, above, 0.5 + 0.5 * n.y) * 0.75);
  // Distant hills take on the colour of the air in front of them.
  vec3 way = normalize(place - eye);
  float far = 1.0 - exp(-max(distance(eye, place) - 20.0, 0.0) * 0.006);
  light = mix(light, skyLight(normalize(vec3(way.x, 0.02, way.z))), far);
  colour = vec4(forScreen(compress(light * 1.25)), 1);
}
