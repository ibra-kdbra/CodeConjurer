#version 330 core
// Everything is a distance: to rings, to the sides of stars, and to the strokes of invented signs.
#include "noise.glsl"
uniform float age;
in vec2 p;
out vec4 light;

float line(float d, float wide) { return smoothstep(wide + 0.008, wide - 0.002, d) + 0.35 * exp(-d * 30.0); }

vec2 turned(vec2 q, float angle) { return mat2(cos(angle), sin(angle), -sin(angle), cos(angle)) * q; }

float segment(vec2 q, vec2 a, vec2 b) {
  vec2 way = b - a;
  return distance(q, a + way * clamp(dot(q - a, way) / dot(way, way), 0.0, 1.0));
}

// Distance to a star with n points: n long lines, each a chord of the circle with radius r.
float star(vec2 q, int n, int skip, float r) {
  float d = 9.0;
  for (int i = 0; i < n; ++i) {
    float a = 6.2831853 * float(i) / float(n), b = 6.2831853 * float(i + skip) / float(n);
    d = min(d, segment(q, r * vec2(cos(a), sin(a)), r * vec2(cos(b), sin(b))));
  }
  return d;
}

// A sign joins four of nine points that lie in three rows. Its number decides which.
float sign_(vec2 q, int number) {
  float d = 9.0;
  vec2 last = vec2(floor(random1(ivec3(number, 0, 81)) * 3.0), 0) - 1.0;
  for (int i = 1; i <= 4; ++i) {
    vec3 r = random3(ivec3(number, i, 81));
    vec2 next = vec2(floor(r.x * 3.0), floor(r.y * 3.0)) - 1.0;
    if (next == last) next.y = -next.y + 0.5;
    d = min(d, segment(q, last, next));
    last = next;
  }
  return d;
}

float ringOfSigns(float middle, float high, int count, float speed, int first) {
  vec2 q = turned(p, speed * age);
  float sector = 6.2831853 / float(count);
  float angle = atan(q.y, q.x) + 3.14159265;
  int number = int(floor(angle / sector)) % count;
  float inSector = angle - (float(number) + 0.5) * sector;
  vec2 at = vec2(inSector * middle, length(q) - middle) / high;
  if (abs(at.x) > 1.6 || abs(at.y) > 1.6) return 0.0;
  return line(sign_(at, number + first) * high, 0.007);
}

void main() {
  float r = length(p);
  if (r > 1.03) discard;
  float sum = line(abs(r - 0.98), 0.012) + line(abs(r - 0.76), 0.007) + line(abs(r - 0.42), 0.007);
  sum += line(star(turned(p, -0.25 * age), 7, 3, 0.76), 0.006);
  sum += line(star(turned(p, 0.45 * age), 3, 1, 0.42), 0.006);
  sum += ringOfSigns(0.87, 0.060, 18, 0.30, 0);
  sum += ringOfSigns(0.20, 0.055, 5, -0.6, 40);
  // Drawn by an invisible hand at the start: a pointer goes round once in 1.6 seconds.
  float drawn = smoothstep(0.0, 0.08, age / 1.6 - (atan(p.y, p.x) / 6.2831853 + 0.5));
  float beat = 0.85 + 0.15 * sin(age * 3.0 - r * 6.0);
  light = vec4(mix(vec3(0.62, 0.30, 1.0), vec3(1.0, 0.72, 0.42), smoothstep(0.5, 0.0, r)) * sum * drawn * beat * 1.25, 0);
}
