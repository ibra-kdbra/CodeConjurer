#version 330 core
#include "light.glsl"
uniform vec3 eye;
in vec3 place, normal;
out vec4 colour;

void main() { colour = vec4(meadowLight(vec3(0.13, 0.15, 0.06), normalize(normal), distance(eye, place)), 1); }
