#version 330 core
#include "waves.glsl"
#include "murk.glsl"
uniform vec3 eye, toSun, sunlight;
uniform sampler2D mirrored;  // the half with the eye, seen in the mirror
uniform sampler2D behind;    // the other half

in vec3 place;
in vec4 seenAt;
out vec4 colour;

// Part of the light that is mirrored between two materials (Fresnel's equations, mean of both
// polarisations). `ratio` is the refractive index of the eye's side divided by that of the other side.
float mirroredPart(float cosine, float ratio) {
  float sine2 = ratio * ratio * (1.0 - cosine * cosine);
  if (sine2 >= 1.0) return 1.0;  // from below at a flat angle: total reflection
  float inner = sqrt(1.0 - sine2);
  float across = (ratio * cosine - inner) / (ratio * cosine + inner);
  float along = (cosine - ratio * inner) / (cosine + ratio * inner);
  return 0.5 * (across * across + along * along);
}

void main() {
  bool above = eye.y >= 0.0;
  vec3 normal = waterNormal(place.xz) * (above ? 1.0 : -1.0);
  vec3 toEye = normalize(eye - place);
  float way = distance(eye, place);

  // Waves bend the ray. In both pictures that is a small shift, smaller for places far away.
  vec2 uv = seenAt.xy / seenAt.w * 0.5 + 0.5;
  vec2 shift = normal.xz / max(way, 1.0);
  vec3 mirror = fromScreen(texture(mirrored, uv + shift * 1.1).rgb);
  vec3 through = fromScreen(texture(behind, uv - shift * 0.7).rgb);
  // The mirrored ray has come through the water to the eye as well.
  if (!above) mirror = throughWater(mirror, way, sunlight);

  float part = mirroredPart(clamp(dot(normal, toEye), 0.02, 1.0), above ? 1.0 / 1.333 : 1.333);
  vec3 light = mix(through, mirror, part);
  if (above) {
    float glint = max(dot(normal, normalize(toEye + toSun)), 0.0);
    light += sunlight * (1.6 * pow(glint, 420.0) + 0.05 * pow(glint, 24.0));
  }
  colour = vec4(forScreen(light), 1);
}
