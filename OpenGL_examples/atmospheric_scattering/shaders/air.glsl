// Light on its way through the air (single scattering). All lengths are units of the scene.
uniform float planet, air;  // radius of the ground and of the end of the air
uniform vec3 toSun;

// Small molecules turn blue light away far more often than red light. Dust treats all colours alike and
// lies lower. For each unit of way at the height of the ground:
const vec3 kMolecules = vec3(0.62, 1.42, 3.30);
const float kDust = 0.75;
const float kMoleculeHeight = 0.13, kDustHeight = 0.055;  // here the density has fallen to 1/e
const vec3 kSunlight = vec3(1.0, 0.98, 0.95) * 11.0;

// Where a ray enters and leaves a sphere around the origin; x > y if it misses.
vec2 crossing(vec3 from, vec3 way, float radius) {
  float middle = -dot(from, way);
  vec3 nearest = from + way * middle;  // more exact than b*b - c when the sphere is far away
  float rest = radius * radius - dot(nearest, nearest);
  if (rest < 0.0) return vec2(1.0, -1.0);
  float half_ = sqrt(rest);
  return vec2(middle - half_, middle + half_);
}

// Density of molecules (x) and dust (y) relative to the ground.
vec2 density(vec3 place) {
  float height = max(length(place) - planet, 0.0);
  return exp(-height / vec2(kMoleculeHeight, kDustHeight));
}

// Amount of air between a place and the end of the air in the direction of the sun. Negative: the planet
// is in the way.
vec2 airTowardsSun(vec3 place) {
  vec2 ground = crossing(place, toSun, planet * 0.9995);
  if (ground.x < ground.y && ground.x > 0.0) return vec2(-1);
  float gap = max(crossing(place, toSun, air).y, 0.0) / 8.0;
  vec2 sum = vec2(0);
  for (int i = 0; i < 8; ++i) sum += density(place + toSun * (float(i) + 0.5) * gap);
  return sum * gap;
}

// The part of the light that is left after this amount of air.
vec3 passes(vec2 amount) { return exp(-(kMolecules * amount.x + kDust * 1.1 * amount.y)); }

struct Air {
  vec3 light;   // sent to the eye by the air itself
  vec3 passes;  // part of the light from behind that still arrives
};

Air lookThrough(vec3 from, vec3 way, float start, float end) {
  Air result = Air(vec3(0), vec3(1));
  if (end <= start) return result;
  const int kSteps = 24;
  float gap = (end - start) / float(kSteps);
  vec3 molecules = vec3(0), dust = vec3(0);
  vec2 walked = vec2(0);
  for (int i = 0; i < kSteps; ++i) {
    vec3 place = from + way * (start + (float(i) + 0.5) * gap);
    vec2 here = density(place) * gap;
    vec2 behind = airTowardsSun(place);
    if (behind.x >= 0.0) {
      // The light of the sun came through the air `behind`, and what turns to the eye here goes through
      // the air walked so far.
      vec3 arrives = passes(walked + 0.5 * here + behind);
      molecules += here.x * arrives;
      dust += here.y * arrives;
    }
    walked += here;
  }
  // Molecules send light forward and back, dust mostly forward (Cornette and Shanks 1992, g = 0.8).
  float turned = dot(way, toSun), g = 0.8;
  float forMolecules = 0.0597 * (1.0 + turned * turned);
  float forDust = 0.1194 * (1.0 - g * g) * (1.0 + turned * turned) /
                  ((2.0 + g * g) * pow(max(1.0 + g * g - 2.0 * g * turned, 1e-4), 1.5));
  result.light = kSunlight * (molecules * kMolecules * forMolecules + dust * kDust * forDust);
  result.passes = passes(walked);
  return result;
}
