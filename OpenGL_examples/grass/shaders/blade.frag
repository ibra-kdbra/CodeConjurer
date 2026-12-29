#version 330 core
#include "light.glsl"
uniform vec3 eye;
in vec3 place, normal, paint;
out vec4 colour;

void main() { colour = vec4(meadowLight(paint, normalize(normal), distance(eye, place)), 1); }
