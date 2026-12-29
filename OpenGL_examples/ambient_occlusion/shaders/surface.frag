#version 330 core
in vec3 normal;
out vec4 stored;

// Alpha tells a surface from the empty background.
void main() { stored = vec4(normalize(normal), 1); }
