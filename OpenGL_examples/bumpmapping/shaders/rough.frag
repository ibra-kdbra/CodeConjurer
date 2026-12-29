#version 330 core
#include "relief.glsl"
uniform vec3 eye, lamp;
uniform bool bumpy, grey;

in vec3 place;
out vec4 colour;

void main() {
  vec2 p = place.xz;
  float height = heightAt(p);
  if (grey) {
    colour = vec4(vec3(clamp(0.5 + height * 2.6, 0.0, 1.0)), 1);
    return;
  }

  vec3 normal = vec3(0, 1, 0);
  if (bumpy) {
    // How much the ground rises over a short way along both axes. A pixel in the distance covers a longer
    // way; measuring over all of it keeps the picture calm.
    float way = max(0.004, 0.5 * max(length(dFdx(p)), length(dFdy(p))));
    float riseX = heightAt(p + vec2(way, 0)) - heightAt(p - vec2(way, 0));
    float riseZ = heightAt(p + vec2(0, way)) - heightAt(p - vec2(0, way));
    // The normal of a surface y = h(x, z) leans away from the direction in which it rises.
    normal = normalize(vec3(-riseX, 2.0 * way, -riseZ));
  }

  vec3 toLamp = lamp - place;
  float strength = 5.0 / (1.5 + dot(toLamp, toLamp));
  toLamp = normalize(toLamp);
  vec3 halfway = normalize(toLamp + normalize(eye - place));
  vec3 stone = relief == 0 ? vec3(0.50, 0.36, 0.25) : vec3(0.38, 0.42, 0.46);
  float facing = max(dot(normal, toLamp), 0.0);
  vec3 light = stone * (0.05 + facing * strength);
  if (facing > 0.0) light += 0.25 * strength * pow(max(dot(normal, halfway), 0.0), 40.0);
  colour = vec4(pow(light / (1.0 + 0.5 * light), vec3(1.0 / 2.2)), 1);
}
