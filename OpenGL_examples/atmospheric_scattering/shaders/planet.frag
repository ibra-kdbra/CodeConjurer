#version 330 core
#include "noise.glsl"
#include "display.glsl"
#include "air.glsl"
uniform mat4 worldFromClip;
uniform vec3 eye;
uniform float pixel;

in vec2 uv;
out vec4 colour;

vec3 space(vec3 way) {
  vec3 p = way * 120.0;
  ivec3 cell = ivec3(floor(p));
  float star = random1(cell) < 0.02 ? smoothstep(0.35, 0.0, distance(p, vec3(cell) + 0.5)) * random1(cell + 77) : 0.0;
  float sun = smoothstep(0.99985, 0.99992, dot(way, toSun));
  return vec3(star * 0.8) + kSunlight * 4.0 * sun;
}

// The ground: sea, islands with beaches, ice at the poles.
vec3 ground(vec3 place, vec3 way) {
  vec3 up = normalize(place);
  float land = layeredNoise(up * 2.6 + 7.0, 6) + 0.10 * abs(up.y);
  float isLand = smoothstep(0.560, 0.566, land);
  vec3 paint = mix(vec3(0.010, 0.045, 0.11), vec3(0.03, 0.14, 0.17), smoothstep(0.50, 0.56, land));
  vec3 soil = mix(vec3(0.48, 0.42, 0.26), vec3(0.10, 0.20, 0.06), smoothstep(0.566, 0.585, land));
  soil = mix(soil, vec3(0.30, 0.26, 0.20), smoothstep(0.62, 0.68, land));
  paint = mix(paint, soil, isLand);
  paint = mix(paint, vec3(0.75, 0.80, 0.85), smoothstep(0.86, 0.92, abs(up.y) + 0.15 * (land - 0.5)));

  vec2 behind = airTowardsSun(up * (planet * 1.0002));
  vec3 sun = behind.x < 0.0 ? vec3(0) : kSunlight * passes(behind);
  float high = max(dot(up, toSun), 0.0);
  vec3 light = paint / 3.14159 * (sun * high + vec3(0.10, 0.16, 0.26) * smoothstep(-0.15, 0.35, dot(up, toSun)));
  // The sun in the sea.
  float glint = pow(max(dot(up, normalize(toSun - way)), 0.0), 180.0);
  return light + sun * 0.09 * glint * (1.0 - isLand);
}

vec3 look(vec3 way, bool hitsGround) {
  vec2 inAir = crossing(eye, way, air);
  float start = max(inAir.x, 0.0), end = inAir.y;
  vec3 behind;
  if (hitsGround) {
    vec2 hit = crossing(eye, way, planet);
    // At the edge the ray may just miss; then the nearest place counts.
    end = hit.x < hit.y ? max(hit.x, 0.0) : max(-dot(eye, way), 0.0);
    behind = ground(eye + way * end, way);
  } else {
    behind = space(way);
  }
  Air seen = lookThrough(eye, way, start, end);
  return behind * seen.passes + seen.light;
}

void main() {
  vec4 far = worldFromClip * vec4(uv * 2.0 - 1.0, 1, 1);
  vec3 way = normalize(far.xyz / far.w - eye);

  // Part of the pixel that the planet covers, from the distance between the ray and its centre.
  float ahead = -dot(eye, way);
  float miss = length(eye + way * ahead);
  float covered = ahead > 0.0 ? clamp((planet - miss) / (pixel * ahead) + 0.5, 0.0, 1.0) : 0.0;
  vec3 light = vec3(0);
  if (covered > 0.0) light += covered * look(way, true);
  if (covered < 1.0) light += (1.0 - covered) * look(way, false);
  colour = vec4(forScreen(compress(light)), 1);
}
