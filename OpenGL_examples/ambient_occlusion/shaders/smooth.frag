#version 330 core
// Mean of 4 x 4 pixels, exactly the size of the pattern. Pixels of another surface do not count.
#include "view.glsl"
uniform sampler2D rough;

in vec2 uv;
out vec4 result;

void main() {
  vec2 pixel = 1.0 / vec2(textureSize(rough, 0));
  float here = placeAt(uv).z;
  float sum = 0.0, total = 0.0;
  for (int y = -2; y < 2; ++y)
    for (int x = -2; x < 2; ++x) {
      vec2 at = uv + vec2(x, y) * pixel;
      float weight = abs(placeAt(at).z - here) < 0.03 * -here ? 1.0 : 0.001;
      sum += weight * textureLod(rough, at, 0.0).r;
      total += weight;
    }
  result = vec4(vec3(sum / total), 1);
}
