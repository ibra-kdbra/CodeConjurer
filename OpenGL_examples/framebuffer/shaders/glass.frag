#version 330 core
// Each splinter shows the picture from a slightly different place.
#include "noise.glsl"
uniform sampler2D picture;
uniform float wide;  // width of the picture divided by its height
in vec2 uv;
out vec4 colour;

const vec2 kHit = vec2(0.62, 0.58);  // where the stone went through
const int kSectors = 11;

void main() {
  // Around the hit the splinters are small, further out large: a grid of cells over the angle and the
  // logarithm of the distance does this.
  vec2 way = (uv - kHit) * vec2(wide, 1);
  vec2 p = vec2(atan(way.y, way.x) / 6.2831853 * float(kSectors), log(length(way) + 0.004) * 2.1);
  ivec2 cell = ivec2(floor(p));
  float first = 9.0, second = 9.0;
  vec3 splinter = vec3(0.5);
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
      ivec2 other = cell + ivec2(x, y);
      // The angle goes round: the last sector is a neighbour of the first.
      vec3 numbers = random3(ivec3((other.x + 5 * kSectors) % kSectors, other.y, 1));
      float d = distance(p, vec2(other) + 0.5 + 0.8 * (numbers.xy - 0.5));
      if (d < first) {
        second = first;
        first = d;
        splinter = numbers;
      } else {
        second = min(second, d);
      }
    }
  vec3 seen = texture(picture, uv + (splinter.xy - 0.5) * 0.09).rgb;
  seen *= 0.85 + 0.3 * splinter.z;  // every splinter leans a little differently to the light
  float crack = 1.0 - smoothstep(0.0, 0.05, second - first);
  colour = vec4(mix(seen, vec3(0.92, 0.97, 1.0), 0.75 * crack), 1);
}
