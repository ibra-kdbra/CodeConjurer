#version 330 core
#include "density.glsl"
uniform mat4 worldFromClip;
uniform sampler2D seen;  // depth of the first solid surface
uniform bool skyOnly;    // the sky behind everything; otherwise the clouds in front of everything

in vec2 uv;
out vec4 result;

float startOf(vec2 pixel) { return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))); }

void main() {
  vec4 far = worldFromClip * vec4(uv * 2.0 - 1.0, texelFetch(seen, ivec2(gl_FragCoord.xy), 0).r * 2.0 - 1.0, 1);
  vec3 way = far.xyz / far.w - eye;
  float end = length(way);
  way /= end;
  if (skyOnly) {
    vec3 light = skyLight(way);
    float towards = max(dot(way, toSun), 0.0);
    light += sunlight * (0.35 * pow(towards, 60.0) + 20.0 * smoothstep(0.9994, 0.9997, towards));
    result = vec4(onScreen(light), 1);
    return;
  }
  result = vec4(0, 0, 0, 1);

  // The part of the ray inside the layer.
  if (abs(way.y) < 1e-4) way.y = 1e-4;
  float a = (kLow - eye.y) / way.y, b = (kHigh - eye.y) / way.y;
  float from = max(min(a, b), 0.0), to = min(max(a, b), end);
  to = min(to, from + 260.0);
  if (from >= to || from > 900.0) return;

  const int kSteps = 44;
  float gap = (to - from) / float(kSteps), start = startOf(gl_FragCoord.xy);
  vec3 light = vec3(0);
  float passes = 1.0;
  float turned = dot(way, toSun);
  float forward = 0.65 + 0.9 * pow(max(turned, 0.0), 6.0);  // a bright edge around the sun
  for (int i = 0; i < kSteps && passes > 0.01; ++i) {
    vec3 place = eye + way * (from + (float(i) + start) * gap);
    float cloud = cloudAt(place);
    if (cloud <= 0.0) continue;
    float up = (place.y - kLow) / (kHigh - kLow);
    // Two lights: the sun, weakened by the cloud between, and the sky, stronger near the top.
    vec3 here = sunlight * sunReaches(place) * forward + overhead * mix(0.55, 1.3, up) + horizon * 0.10;
    float kept = exp(-cloud * gap * 0.22);
    light += passes * (1.0 - kept) * here;
    passes *= kept;
  }
  // Clouds in the distance fade into the horizon.
  float near = exp(-max(from - 130.0, 0.0) * 0.005);
  float covered = (1.0 - passes) * near;
  if (covered <= 0.0) return;
  result = vec4(onScreen(light / (1.0 - passes)) * covered, 1.0 - covered);
}
