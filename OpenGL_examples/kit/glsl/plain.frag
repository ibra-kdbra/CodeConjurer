#version 330 core
uniform vec3 paint;
out vec4 colour;

void main() { colour = vec4(paint, 1); }
