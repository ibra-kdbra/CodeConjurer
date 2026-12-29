// The whole blade as a function: number of the blade and number of the corner in, place and light out.
// Both ways of drawing call it; so they show the same meadow, and no blade needs memory.
#include "noise.glsl"
#include "meadow.glsl"
uniform float time;
uniform int blades;
uniform vec3 eye;
uniform float thinnest;

struct Corner {
  vec3 place, normal, paint;
};

// Corners 0 and 1 are the root, 2 to 5 the middle, 6 is the tip:   0 1 | 2 3 | 4 5 | 6
Corner bladeCorner(int blade, int corner) {
  float along = float(corner / 2) / 3.0;  // 0 at the root, 1 at the tip
  float side = corner == 6 ? 0.0 : (corner & 1) == 0 ? -1.0 : 1.0;

  // One blade in every cell of a grid, at a random place inside.
  int cells = int(ceil(sqrt(float(blades))));
  ivec2 cell = ivec2(blade % cells, blade / cells);
  vec3 a = random3(ivec3(cell, 1)), b = random3(ivec3(cell, 2));
  vec2 root = ((vec2(cell) + a.xy) / float(cells) - 0.5) * kSide;

  float size = mix(0.45, 1.0, a.z) * (0.75 + 0.5 * valueNoise(vec3(root * 0.35, 0)));
  float turn = 6.2831853 * b.x;
  vec3 across = vec3(cos(turn), 0, sin(turn));

  // Gusts travel over the meadow; every blade trembles a little on its own.
  float gust = valueNoise(vec3(root * 0.16 - vec2(1.1, 0.4) * time, 4.0));
  float tremble = 0.12 * sin(time * (3.0 + 2.0 * b.y) + 6.28 * b.z);
  vec2 lean = vec2(0.94, 0.34) * (gust * 0.9 + tremble * (0.3 + gust)) + (b.yz - 0.5) * 0.5;

  // The square makes the root stand still and the tip move most. A bent blade does not reach as high.
  float bend = along * along;
  vec3 place = vec3(root.x, groundHeight(root) - 0.03, root.y);
  place += size * vec3(lean.x * bend, along * (1.0 - 0.25 * dot(lean, lean) * along), lean.y * bend);
  float wide = max(0.028 * size, thinnest * distance(eye, place));
  place += across * side * 0.5 * wide * (1.0 - 0.7 * along);

  Corner result;
  result.place = place;
  // The light of a single flat blade would flicker; a normal between ground and blade looks soft.
  result.normal = normalize(vec3(across.z, 0, -across.x) * (0.35 + 0.1 * side) + groundNormal(root) * 1.2 + vec3(lean.x, 0, lean.y) * bend);
  vec3 young = vec3(0.30, 0.46, 0.10), dry = vec3(0.52, 0.48, 0.18);
  result.paint = mix(young, dry, smoothstep(0.55, 0.95, b.z)) * mix(0.25, 1.15, along);
  return result;
}
