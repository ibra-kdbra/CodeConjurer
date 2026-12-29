// The cloud at a place, and the light on it.
uniform sampler3D cube;
uniform float amount;  // 0 no clouds, 1 the whole sky
uniform float time;
uniform vec3 eye, toSun, sunlight, overhead, horizon;

const float kLow = 42.0, kHigh = 66.0;  // the layer, in units above the ground

// 0 outside the clouds. For a place inside the layer.
float cloudAt(vec3 place) {
  float up = (place.y - kLow) / (kHigh - kLow);
  if (up <= 0.0 || up >= 1.0 || amount <= 0.0) return 0.0;
  vec3 p = place + vec3(2.2, 0, 0.9) * time;  // wind
  float shape = 0.72 * textureLod(cube, p * vec3(0.0055, 0.008, 0.0055), 0.0).r + 0.28 * textureLod(cube, p.yzx * 0.021, 0.0).r;
  // Flat below, round above.
  float profile = smoothstep(0.0, 0.12, up) * (1.0 - smoothstep(0.35, 1.0, up) * 0.8);
  // Where the noise is above a limit there is cloud. The amount moves the limit.
  float limit = mix(0.70, 0.08, amount);
  return smoothstep(limit, limit + 0.22, shape * mix(0.75, 1.0, profile)) * profile;
}

// Part of the sunlight that reaches a place in or below the layer.
float sunReaches(vec3 place) {
  float from = max((kLow - place.y) / toSun.y, 0.0), to = max((kHigh - place.y) / toSun.y, 0.0);
  float way = min(to - from, 45.0);
  float sum = 0.0;
  for (int i = 0; i < 5; ++i) sum += cloudAt(place + toSun * (from + way * (float(i) + 0.5) / 5.0));
  return exp(-sum * way / 5.0 * 0.16);
}

vec3 skyLight(vec3 way) { return mix(overhead, horizon, pow(1.0 - clamp(way.y, 0.0, 1.0), 3.5)); }

vec3 onScreen(vec3 light) { return pow(light / (1.0 + 0.45 * light), vec3(1.0 / 2.2)); }
