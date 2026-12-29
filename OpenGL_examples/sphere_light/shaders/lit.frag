#version 330 core
#include "lamp.glsl"
uniform int detail;

flat in vec3 facetLight;
in vec3 cornerLight;
in vec3 place, normal;
out vec4 colour;

void main() {
  if (detail == 0) colour = vec4(facetLight, 1);
  else if (detail == 1) colour = vec4(cornerLight, 1);
  else colour = vec4(lampLight(place, normalize(normal)), 1);
}
