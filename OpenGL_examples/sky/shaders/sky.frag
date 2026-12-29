#version 330 core
#include "noise.glsl"
#include "colours.glsl"
uniform mat4 worldFromClip;
uniform vec3 eye;

in vec2 uv;
out vec4 colour;

float stars(vec3 way) {
  vec3 p = way * 90.0;
  ivec3 cell = ivec3(floor(p));
  vec3 numbers = random3(cell);
  if (numbers.x > 0.045) return 0.0;
  float d = distance(p, vec3(cell) + 0.3 + 0.4 * random3(cell + ivec3(41)));
  return smoothstep(0.22, 0.0, d) * numbers.y;
}

void main() {
  vec4 far = worldFromClip * vec4(uv * 2.0 - 1.0, 1, 1);
  vec3 way = normalize(far.xyz / far.w - eye);
  vec3 light = skyLight(way);

  light += stars(way) * moods().z * smoothstep(0.0, 0.2, way.y);
  // The disc, 1.3 degrees in radius, and the glare around it.
  float towards = dot(way, toSun);
  vec3 sun = sunlight();
  light += sun * 6.0 * smoothstep(cos(radians(1.45)), cos(radians(1.2)), towards);
  light += sun * (0.30 * pow(max(towards, 0.0), 350.0) + 0.10 * pow(max(towards, 0.0), 24.0));
  colour = vec4(forScreen(compress(light * 1.25)), 1);
}
