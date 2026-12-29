#version 330 core
// texture() compares the uv of neighbouring pixels and so knows how much of the picture one pixel covers.
uniform sampler2D picture;
in vec2 uv;
out vec4 colour;

void main() { colour = vec4(texture(picture, uv).rgb, 1); }
