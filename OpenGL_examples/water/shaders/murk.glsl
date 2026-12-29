// What water does to light on its way. Red light is lost first.
const vec3 kLoss = vec3(0.42, 0.13, 0.10);  // for each unit

vec3 throughWater(vec3 light, float way, vec3 sunlight) {
  vec3 passes = exp(-kLoss * way);
  // The water itself sends a little of the light from above to the eye.
  vec3 own = vec3(0.02, 0.10, 0.13) * (0.25 + 0.75 * max(max(sunlight.r, sunlight.g), sunlight.b));
  return light * passes + own * (1.0 - exp(-0.35 * way));
}

// How much of the straight way from a to b lies below the surface.
float wayInWater(vec3 a, vec3 b) {
  float low = min(a.y, b.y), high = max(a.y, b.y);
  if (low >= 0.0) return 0.0;
  float share = high <= 0.0 ? 1.0 : low / (low - high);
  return share * distance(a, b);
}

vec3 forScreen(vec3 light) { return pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2)); }
vec3 fromScreen(vec3 value) { return pow(value, vec3(2.2)); }
