#version 330 core
uniform sampler2D picture;
uniform vec2 way;
uniform float radius;
in vec2 uv;
out vec4 light;

void main() {
  vec3 sum = texture(picture, uv).rgb;
  float total = 1.0;
  for (int i = 1; i <= 16; ++i) {
    float d = float(i) / 16.0 * 2.5, weight = exp(-0.5 * d * d);
    vec2 shift = way * d * radius;
    sum += weight * (texture(picture, uv + shift).rgb + texture(picture, uv - shift).rgb);
    total += 2.0 * weight;
  }
  light = vec4(sum / total, 1);
}
