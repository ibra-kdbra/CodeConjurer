#version 330 core
// Runs once for each pixel. `blended` is the mean of the three corners, weighted by how near they are.
in vec3 blended;
out vec4 colour;

void main() { colour = vec4(blended, 1); }
