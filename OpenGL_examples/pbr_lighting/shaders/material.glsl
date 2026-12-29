// How much of the light from one direction a surface sends into another one.
//
// base:  colour of the surface
// metal: 0 plastic, wood, stone: white highlights, and a coloured body; 1 metal: coloured highlights only
// rough: 0 polished, 1 chalk

const float kPi = 3.14159265;

// Part of the light that is mirrored at the surface; every material becomes a mirror at a flat angle
// (Schlick 1994). `straight` is the part when looking straight at it.
vec3 mirroredPart(vec3 straight, float cosine) { return straight + (1.0 - straight) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0); }

vec3 straightPart(vec3 base, float metal) { return mix(vec3(0.04), base, metal); }

// The surface is thought of as many tiny mirrors. Part 1: how many of them are turned so that they
// mirror from `toLight` to `toEye` (Trowbridge and Reitz 1975, known as GGX).
float turnedRight(float cosine, float spread) {
  float s = spread * spread, d = cosine * cosine * (s - 1.0) + 1.0;
  return s / (kPi * d * d);
}

// Part 2: how many of those are not hidden behind their neighbours, from the light and from the eye
// (Smith 1967, Heitz 2014), already divided by 4 * toLight * toEye.
float notHidden(float light, float eyeward, float spread) {
  float s = spread * spread;
  return 0.5 / max(light * sqrt(eyeward * eyeward * (1.0 - s) + s) + eyeward * sqrt(light * light * (1.0 - s) + s), 1e-5);
}

// Result: light to the eye for one unit of light that arrives, the cosine included.
vec3 sentToEye(vec3 normal, vec3 toEye, vec3 toLight, vec3 base, float metal, float rough) {
  float light = dot(normal, toLight), eyeward = max(dot(normal, toEye), 1e-3);
  if (light <= 0.0) return vec3(0);
  vec3 halfway = normalize(toLight + toEye);
  float spread = max(rough * rough, 0.0025);
  vec3 straight = straightPart(base, metal);
  vec3 mirrored = mirroredPart(straight, dot(toLight, halfway)) * turnedRight(dot(normal, halfway), spread) *
                  notHidden(light, eyeward, spread);
  // Light that is not mirrored enters the body and leaves it, coloured, in all directions. It passes the
  // surface twice; without both factors a white body would send out more than it gets.
  vec3 enters = (1.0 - mirroredPart(straight, light)) * (1.0 - mirroredPart(straight, eyeward));
  vec3 body = (1.0 - metal) * base / kPi * enters;
  return (body + mirrored) * light;
}
