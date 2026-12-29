#version 330 core
#include "display.glsl"
uniform sampler2D picture, glow;
in vec2 uv;
out vec4 colour;

void main() { colour = vec4(forScreen(compress(texture(picture, uv).rgb + 0.9 * texture(glow, uv).rgb)), 1); }
