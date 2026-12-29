// Random and smooth functions of a place. Integer arithmetic gives the same result on every card.

uint mixBits(uint h) {
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  return h ^ (h >> 16);
}

// 0 to 1, from up to three whole numbers.
float random1(ivec3 cell) {
  uint h = mixBits(uint(cell.x) + 0x9e3779b9u);
  h = mixBits(h ^ (uint(cell.y) + 0x632be5abu));
  h = mixBits(h ^ (uint(cell.z) + 0x85ebca6bu));
  return float(h >> 8) / 16777216.0;
}

vec3 random3(ivec3 cell) {
  return vec3(random1(cell), random1(cell + ivec3(0, 0, 7919)), random1(cell + ivec3(0, 0, 15838)));
}

// Values at the corners of a cube grid, blended smoothly; 0 to 1.
float valueNoise(vec3 p) {
  vec3 whole = floor(p), part = p - whole;
  ivec3 cell = ivec3(whole);
  vec3 t = part * part * (3.0 - 2.0 * part);
  vec4 near = vec4(random1(cell), random1(cell + ivec3(1, 0, 0)), random1(cell + ivec3(0, 1, 0)),
                   random1(cell + ivec3(1, 1, 0)));
  vec4 far = vec4(random1(cell + ivec3(0, 0, 1)), random1(cell + ivec3(1, 0, 1)), random1(cell + ivec3(0, 1, 1)),
                  random1(cell + ivec3(1, 1, 1)));
  vec4 slice = mix(near, far, t.z);
  vec2 line = mix(slice.xy, slice.zw, t.y);
  return mix(line.x, line.y, t.x);
}

// Several sizes of noise together; 0 to 1.
float layeredNoise(vec3 p, int layers) {
  float sum = 0.0, weight = 0.5, total = 0.0;
  for (int i = 0; i < layers; ++i) {
    sum += weight * valueNoise(p);
    total += weight;
    weight *= 0.5;
    p = p * 2.03 + vec3(11.7, 5.3, 8.9);
  }
  return sum / total;
}
