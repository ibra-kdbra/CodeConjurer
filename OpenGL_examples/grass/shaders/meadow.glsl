// Shape of the ground, for the ground itself and for the roots.
const float kSide = 56.0;  // of the meadow, in units

float groundHeight(vec2 p) {
  return 0.9 * sin(p.x * 0.13 + 0.4) * cos(p.y * 0.11) + 0.35 * sin(p.x * 0.31 - p.y * 0.23 + 1.0);
}

vec3 groundNormal(vec2 p) {
  const float e = 0.05;
  return normalize(vec3(groundHeight(p - vec2(e, 0)) - groundHeight(p + vec2(e, 0)), 2.0 * e,
                        groundHeight(p - vec2(0, e)) - groundHeight(p + vec2(0, e))));
}
