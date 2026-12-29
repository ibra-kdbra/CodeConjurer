// How much of the light reaches a place: 0 in the shadow, 1 outside.
uniform sampler2D depths;           // the shadow map as plain numbers
uniform sampler2DShadow comparing;  // the same map, compared and blended by the graphics card
uniform mat4 mapFromWorld;          // to texture coordinates (x, y) and depth (z), all 0 to 1
uniform mat3 mapFromNormal;
uniform int filterKind;

vec3 inMap = vec3(0);   // the place, in the coordinates of the map
vec2 slope = vec2(0);   // how the depth of its surface grows with x and y

// A map pixel holds the depth at its centre, but the place lies somewhere beside it. On a surface that is
// not at a right angle to the light the two depths differ, and the surface would throw stripes of shadow
// on itself. The usual cure is a constant that is subtracted, which cuts off the foot of every shadow.
// Here the depth that the surface itself has at the centre of the map pixel is compared instead.
float surfaceDepth(vec2 at) { return inMap.z + dot(slope, at - inMap.xy) - 0.00006; }

float reaches(ivec2 pixel) {
  ivec2 side = textureSize(depths, 0);
  if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, side))) return 1.0;
  return surfaceDepth((vec2(pixel) + 0.5) / vec2(side)) <= texelFetch(depths, pixel, 0).r ? 1.0 : 0.0;
}

// The nearest map pixel decides alone.
float raw() { return reaches(ivec2(floor(inMap.xy * vec2(textureSize(depths, 0))))); }

// Mean of the nearest map pixel and its eight neighbours: ten grades from dark to bright.
float mean3x3() {
  ivec2 pixel = ivec2(floor(inMap.xy * vec2(textureSize(depths, 0))));
  float sum = 0.0;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) sum += reaches(pixel + ivec2(x, y));
  return sum / 9.0;
}

// Mean over a square of n x n map pixels that moves smoothly with the place: the outer rows count by the
// part of them that the square covers. n = 1 blends the four nearest answers.
float interpolated(int n) {
  vec2 corner = inMap.xy * vec2(textureSize(depths, 0)) - 0.5 * float(n);
  ivec2 first = ivec2(floor(corner));
  vec2 part = corner - floor(corner);
  float sum = 0.0;
  for (int y = 0; y <= n; ++y)
    for (int x = 0; x <= n; ++x) {
      vec2 weight = vec2(x == 0 ? 1.0 - part.x : x == n ? part.x : 1.0, y == 0 ? 1.0 - part.y : y == n ? part.y : 1.0);
      sum += weight.x * weight.y * reaches(first + ivec2(x, y));
    }
  return sum / float(n * n);
}

// The same square of 3 x 3 with four questions instead of sixteen. The card blends 2 x 2 answers; asked at
// the right place between them it gives them exactly the weights that they have in interpolated(3):
// 1-p, 1, 1, p for the four columns become two questions with the weights 2-p and 1+p.
// One question has only one depth, so here a small amount has to be subtracted.
float fast3x3() {
  vec2 side = vec2(textureSize(depths, 0));
  vec2 corner = inMap.xy * side - 1.5;
  vec2 first = floor(corner), part = corner - first;
  vec2 weightA = 2.0 - part, weightB = 1.0 + part;
  vec2 a = (first + 0.5 + 1.0 / weightA) / side;
  vec2 b = (first + 2.5 + part / weightB) / side;
  float margin = (abs(slope.x) + abs(slope.y)) / side.x;
  float sum = weightA.x * weightA.y * texture(comparing, vec3(a, surfaceDepth(a) - margin)) +
              weightB.x * weightA.y * texture(comparing, vec3(b.x, a.y, surfaceDepth(vec2(b.x, a.y)) - margin)) +
              weightA.x * weightB.y * texture(comparing, vec3(a.x, b.y, surfaceDepth(vec2(a.x, b.y)) - margin)) +
              weightB.x * weightB.y * texture(comparing, vec3(b, surfaceDepth(b) - margin));
  return sum / 9.0;
}

float lightReaches(vec3 place, vec3 normal) {
  if (filterKind == 0) return 1.0;
  inMap = (mapFromWorld * vec4(place, 1)).xyz;
  // Nothing is known outside the map; such places are lit.
  if (any(lessThan(inMap, vec3(0))) || any(greaterThan(inMap, vec3(1)))) return 1.0;
  // The triangle counts here, not the rounded normal that is used for the light. Its plane
  // n.x*x + n.y*y + n.z*z = const has the depth slope -n.xy / n.z.
  vec3 flatNormal = cross(dFdx(place), dFdy(place));
  if (dot(flatNormal, normal) < 0.0) flatNormal = -flatNormal;
  vec3 n = mapFromNormal * flatNormal;
  slope = clamp(-n.xy / min(n.z, -1e-7 * length(n)), vec2(-40), vec2(40));

  if (filterKind == 1) return raw();
  if (filterKind == 2) return interpolated(1);
  if (filterKind == 3) return mean3x3();
  if (filterKind == 4) return interpolated(3);
  if (filterKind == 5) return interpolated(7);
  return fast3x3();
}
