#version 330 core
#include "lamp.glsl"
uniform mat4 clipFromWorld;
uniform vec3 shift;

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
flat out vec3 facetLight;  // not blended: the whole triangle gets the value of one corner
out vec3 cornerLight;      // blended between the corners
out vec3 place, normal;

void main() {
  place = position + shift;
  normal = direction;
  cornerLight = lampLight(place, normal);
  facetLight = cornerLight;
  gl_Position = clipFromWorld * vec4(place, 1);
}
