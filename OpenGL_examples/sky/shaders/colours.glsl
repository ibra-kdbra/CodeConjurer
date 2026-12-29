// Colours of the sky for a direction, mixed from three moods: day, dusk and night.
#include "display.glsl"
uniform vec3 toSun;

// Shares of the three moods. The sums are always 1 and change without a jump.
vec3 moods() {
  float night = smoothstep(0.02, -0.28, toSun.y);
  float day = smoothstep(0.02, 0.42, toSun.y);
  return vec3(day, 1.0 - day - night, night);
}

// Light that comes directly from the sun: white from above, red through the long way of air at the
// horizon, nothing from below.
vec3 sunlight() {
  float high = toSun.y;
  vec3 tint = mix(vec3(1.0, 0.36, 0.12), vec3(1.0, 0.96, 0.88), smoothstep(-0.02, 0.38, high));
  return tint * 1.5 * smoothstep(-0.06, 0.10, high);
}

vec3 skyLight(vec3 way) {
  vec3 mood = moods();
  float up = clamp(way.y, 0.0, 1.0), low = pow(1.0 - up, 4.0);
  float towards = dot(way, toSun) * 0.5 + 0.5;  // 1 at the side of the sun

  vec3 day = mix(vec3(0.10, 0.27, 0.68), vec3(0.50, 0.68, 0.88), low);
  // At dusk the colours lie in layers, and only at the side of the sun.
  vec3 glow = mix(vec3(0.42, 0.20, 0.28), vec3(1.10, 0.42, 0.10), pow(1.0 - up, 9.0));
  vec3 dusk = mix(mix(vec3(0.07, 0.11, 0.27), vec3(0.22, 0.20, 0.32), low), glow, low * towards * towards * towards);
  vec3 night = mix(vec3(0.004, 0.007, 0.022), vec3(0.014, 0.022, 0.050), low);
  return day * mood.x + dusk * mood.y + night * mood.z;
}
