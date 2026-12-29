#version 330 core
#include "material.glsl"
#include "display.glsl"
uniform vec3 eye, base, haze;
uniform float metal, rough;
uniform vec3 lamps[4];

in vec3 place, normal;
out vec4 colour;

// A studio around the balls, so that polished metal has something to mirror: dark floor, grey walls, and a
// wide soft light above. The rougher the surface, the more directions flow together.
vec3 studio(vec3 way, float blur) {
  float soft = mix(0.05, 0.9, blur);
  vec3 light = mix(vec3(0.10, 0.10, 0.11), vec3(0.24, 0.27, 0.32), smoothstep(-soft, soft, way.y));
  float window = smoothstep(0.62 - soft * 0.5, 0.62 + soft * 0.5, way.y) * (1.0 - 0.6 * blur);
  float side = smoothstep(0.80 - soft * 0.6, 0.80 + soft * 0.4, -way.x) * (1.0 - 0.7 * blur);
  return light + vec3(1.0, 0.97, 0.92) * window * 0.9 + vec3(0.45, 0.60, 0.85) * side * 0.6;
}

void main() {
  vec3 n = normalize(normal), toEye = normalize(eye - place);
  vec3 light = vec3(0);
  for (int i = 0; i < 4; ++i) {
    vec3 way = lamps[i] - place;
    light += vec3(1.0, 0.96, 0.90) * 26.0 / dot(way, way) * sentToEye(n, toEye, normalize(way), base, metal, rough);
  }
  // The studio lights the body from all sides and is mirrored in the surface.
  vec3 straight = straightPart(base, metal);
  float eyeward = max(dot(n, toEye), 0.0);
  vec3 mirrored = straight + (max(vec3(1.0 - rough), straight) - straight) * pow(1.0 - eyeward, 5.0);
  light += (1.0 - mirrored) * (1.0 - metal) * base * studio(n, 1.0);
  light += mirrored * studio(reflect(-toEye, n), rough);

  float far = smoothstep(14.0, 34.0, distance(eye, place));
  colour = vec4(mix(forScreen(compress(light)), haze, far), 1);
}
