#version 330 core
uniform sampler2D picture;
uniform bool inverted;
in vec2 uv;
out vec4 colour;

void main() {
  vec3 seen = texture(picture, uv).rgb;
  colour = vec4(inverted ? 1.0 - seen : seen, 1);
}
