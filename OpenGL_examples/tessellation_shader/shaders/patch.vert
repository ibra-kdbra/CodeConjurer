#version 400 core
// Nothing to do yet: the corners are only passed on.
layout(location = 0) in vec3 position;
out vec3 corner;

void main() { corner = position; }
