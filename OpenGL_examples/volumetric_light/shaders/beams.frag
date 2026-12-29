#version 330 core
#include "display.glsl"
// Walks along the view ray through the layer of fog and collects the light that the fog sends to the eye.
uniform sampler2D behind;  // the picture without fog
uniform sampler2D seen;    // depth of the first visible surface
uniform sampler2D depths;  // the shadow map
uniform mat4 worldFromClip, mapFromWorld;
uniform vec3 eye, toLight;
uniform int steps;

in vec2 uv;
out vec4 colour;

const float kTop = 4.6;       // height of the layer
const float kFarthest = 40.0;  // enough for the whole courtyard
const float kDensity = 0.085;  // at the ground, for one unit of way

float density(float height) {
  float part = clamp(1.0 - height / kTop, 0.0, 1.0);
  return kDensity * part * (2.0 - part);
}

bool lit(vec3 place) {
  vec3 p = (mapFromWorld * vec4(place, 1)).xyz;
  if (any(lessThan(p, vec3(0))) || any(greaterThan(p, vec3(1)))) return true;
  return p.z <= textureLod(depths, p.xy, 0.0).r;
}

// A different start for neighbouring pixels turns the bands of a coarse walk into fine grain
// (interleaved gradient noise, J. Jimenez 2014).
float startOf(vec2 pixel) { return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))); }

// Fog adds its own light and leaves only a part of what is behind it. Light can only be added as an amount of
// light, not as the value for the screen.
void finish(vec3 light, float passes) {
  vec3 surface = fromScreen(texelFetch(behind, ivec2(gl_FragCoord.xy), 0).rgb);
  colour = vec4(forScreen(light + passes * surface), 1);
}

void main() {
  float depth = texelFetch(seen, ivec2(gl_FragCoord.xy), 0).r;
  vec4 end = worldFromClip * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1);
  vec3 way = end.xyz / end.w - eye;
  float far = length(way);
  way /= far;
  far = min(far, kFarthest);

  // Only the part of the ray between the ground and the top of the layer counts.
  float from = 0.0, to = far;
  if (abs(way.y) > 1e-5) {
    float a = -eye.y / way.y, b = (kTop - eye.y) / way.y;
    from = max(from, min(a, b));
    to = min(to, max(a, b));
  } else if (eye.y > kTop || eye.y < 0.0) {
    to = from;
  }
  if (to <= from) {
    finish(vec3(0), 1.0);
    return;
  }

  // Fog sends more light forward than to the side (Henyey and Greenstein 1941, g = 0.7).
  float turned = dot(way, toLight), g = 0.7;
  float forward = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * turned, 1.5);
  vec3 sunlit = vec3(1.0, 0.74, 0.40) * (0.01 + 0.27 * forward);
  const vec3 shaded = vec3(0.006, 0.010, 0.020);

  float gap = (to - from) / float(steps);
  float start = startOf(gl_FragCoord.xy);
  vec3 light = vec3(0);
  float passes = 1.0;  // part of the light that comes through the fog walked so far
  for (int i = 0; i < steps; ++i) {
    vec3 place = eye + way * (from + (float(i) + start) * gap);
    float kept = exp(-density(place.y) * gap);
    light += passes * (1.0 - kept) * (lit(place) ? sunlit : shaded);
    passes *= kept;
  }
  finish(light, passes);
}
