#version 330 core
// The light that is everywhere, and the lamps themselves.
#include "hall.glsl"
uniform sampler2D normals, colours;
in vec2 uv;
out vec4 light;

void main() {
  float kind = texture(normals, uv).w;
  vec3 paint = texture(colours, uv).rgb;
  light = vec4(kind > 1.5 ? paint * 2.0 : paint * kAmbient, 1);
}
