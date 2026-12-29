#version 330 core
#include "lamps.glsl"
#include "hall.glsl"
in vec3 place, normal, paint;
out vec4 light;

void main() {
  vec3 n = normalize(normal), sum = paint * kAmbient;
  for (int i = 0; i < 48; ++i) sum += lampLight(lampPlaces[i], lampColours[i], place, n, paint);
  light = vec4(sum, 1);
}
