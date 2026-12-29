#version 330 core
#include "waves.glsl"
#include "murk.glsl"
uniform vec3 eye, toSun, sunlight;

in vec3 place, normal, paint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  vec3 sun = sunlight * max(dot(n, toSun), 0.0);
  float depth = max(-place.y, 0.0);
  if (depth > 0.0) {
    // The light bends at the surface and reaches this place from a point beside it.
    vec3 inside = refract(-toSun, vec3(0, 1, 0), 1.0 / 1.333);
    vec2 entry = place.xz - inside.xz / inside.y * place.y;
    // A crest works like a lens: how strongly follows from how much the surface is curved there.
    const float e = 0.08;
    float curved = (waterHeight(entry + vec2(e, 0)) + waterHeight(entry - vec2(e, 0)) + waterHeight(entry + vec2(0, e)) +
                    waterHeight(entry - vec2(0, e)) - 4.0 * waterHeight(entry)) / (e * e);
    sun *= clamp(1.0 / max(1.0 + 0.25 * depth * curved, 0.35), 0.5, 2.6);
    sun *= exp(-kLoss * depth / max(-inside.y, 0.3));
  }
  vec3 sky = mix(vec3(0.10, 0.10, 0.09), vec3(0.17, 0.22, 0.27), 0.5 + 0.5 * n.y) * exp(-kLoss * depth);
  sky *= 0.25 + 0.75 * step(0.01, sunlight.g);
  vec3 light = throughWater(paint * (sky + sun), wayInWater(eye, place), sunlight);
  colour = vec4(forScreen(light), 1);
}
