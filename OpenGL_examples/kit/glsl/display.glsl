// From the amount of light to the value that a screen expects.

// Bright light approaches white slowly instead of being cut off; dark light stays almost unchanged.
vec3 compress(vec3 light) {
  float peak = max(max(light.r, light.g), max(light.b, 1e-6));
  return light * ((1.0 - exp(-peak)) / peak);
}

// Screens darken what they get; this is the opposite.
vec3 forScreen(vec3 light) { return pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2)); }
vec3 fromScreen(vec3 value) { return pow(value, vec3(2.2)); }
