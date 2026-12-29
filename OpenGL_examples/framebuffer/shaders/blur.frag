#version 330 core
// Mean along one direction, with weights from a bell curve.
uniform sampler2D picture;
uniform vec2 way;      // one pixel along the direction
uniform float radius;  // standard deviation of the curve in pixels
in vec2 uv;
out vec4 colour;

void main() {
  float reach = max(ceil(2.5 * radius), 1.0);  // beyond that the weights are too small to matter
  int count = int(min(reach, 60.0));
  float gap = reach / float(count);
  vec3 sum = texture(picture, uv).rgb;
  float total = 1.0;
  for (int i = 1; i <= count; ++i) {
    float d = float(i) * gap;
    float weight = exp(-0.5 * d * d / (radius * radius));
    // The same weight on both sides: the picture does not move.
    sum += weight * (texture(picture, uv + way * d).rgb + texture(picture, uv - way * d).rgb);
    total += 2.0 * weight;
  }
  colour = vec4(sum / total, 1);  // the weights add up to one: the picture does not get darker
}
