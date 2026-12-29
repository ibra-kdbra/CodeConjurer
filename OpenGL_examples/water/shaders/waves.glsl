// Height of the water at a place and a time.
#include "noise.glsl"
uniform int waves;
uniform float time;

// A long wave in one direction. In deep water long waves are faster: speed^2 grows with the length.
float wave(vec2 p, vec2 way, float length_, float high) {
  float k = 6.2831853 / length_;
  return high * sin(k * dot(p, normalize(way)) - sqrt(9.81 * k) * 0.45 * time);
}

// Circles around the places where drops fall; every place gets a new drop after some seconds.
float rings(vec2 p) {
  float sum = 0.0;
  for (int i = 0; i < 6; ++i) {
    float period = 5.0 + float(i) * 0.7, turns = time / period + float(i) * 0.37;
    int drop = int(floor(turns));
    float age = fract(turns) * period;
    vec2 middle = (random3(ivec3(i, drop, 21)).xy - 0.5) * vec2(14, 8);
    float d = distance(p, middle), front = 1.5 * age;
    float inside = smoothstep(front + 0.2, front - 0.6, d) * exp(-0.35 * d - 0.5 * age);
    sum += 0.09 * inside * sin(7.0 * (d - front));
  }
  return sum;
}

float waterHeight(vec2 p) {
  if (waves == 0) return wave(p, vec2(1.0, 0.25), 3.4, 0.040) + wave(p, vec2(0.8, 0.6), 2.1, 0.018) + wave(p, vec2(1, -0.2), 1.1, 0.006);
  if (waves == 1) return wave(p, vec2(1, 0.9), 1.9, 0.026) + wave(p, vec2(-1, 0.8), 1.7, 0.026) + wave(p, vec2(0.1, -1), 0.8, 0.006);
  if (waves == 2) return rings(p);
  return 0.055 * (valueNoise(vec3(p * 2.3 + vec2(0.7, 0.2) * time, time * 0.9)) - 0.5) +
         0.022 * (valueNoise(vec3(p * 6.1 - vec2(0.3, 0.8) * time, time * 1.3)) - 0.5);
}

vec3 waterNormal(vec2 p) {
  const float e = 0.02;
  return normalize(vec3(waterHeight(p - vec2(e, 0)) - waterHeight(p + vec2(e, 0)), 2.0 * e,
                        waterHeight(p - vec2(0, e)) - waterHeight(p + vec2(0, e))));
}
