#version 330 core
uniform sampler2D letters;
in vec2 uv;
out vec4 colour;

void main() { colour = textureLod(letters, uv, 0.0); }
