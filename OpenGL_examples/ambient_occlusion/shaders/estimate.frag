#version 330 core
#include "noise.glsl"
#include "view.glsl"
uniform sampler2D normals;
uniform mat4 clipFromView;
uniform vec3 samples[24];
uniform bool turned;     // other directions for every pixel of a 4 x 4 square
uniform bool onlyAbove;  // half sphere above the surface instead of the whole one

in vec2 uv;
out vec4 result;

const float kRadius = 1.1;

void main() {
  vec4 stored = texture(normals, uv);
  if (stored.a < 0.5) {  // background
    result = vec4(1);
    return;
  }
  vec3 normal = normalize(stored.xyz);
  vec3 place = placeAt(uv);
  // Depths of a flat surface have rounding errors; a sample counts only if it is clearly covered.
  float margin = 0.012 + 0.0015 * -place.z;
  vec3 mirror = normalize(random3(ivec3(ivec2(gl_FragCoord.xy) % 4, 11)) - 0.5);

  float covered = 0.0, asked = 0.0;
  for (int i = 0; i < 24; ++i) {
    vec3 way = turned ? reflect(samples[i], mirror) : samples[i];
    if (onlyAbove && dot(way, normal) < 0.0) way = -way;
    vec3 probe = place + way * kRadius;
    vec4 clip = clipFromView * vec4(probe, 1);
    vec2 at = clip.xy / clip.w * 0.5 + 0.5;
    if (any(lessThan(at, vec2(0))) || any(greaterThan(at, vec2(1)))) continue;  // not in the picture
    asked += 1.0;
    float front = placeAt(at).z;  // the surface that is seen in the direction of the sample
    if (front > probe.z + margin) {
      // A surface far in front of this place belongs to another object and keeps no light away from here.
      covered += 1.0 - smoothstep(0.7 * kRadius, 1.6 * kRadius, front - place.z);
    }
  }
  result = vec4(vec3(1.0 - covered / max(asked, 1.0)), 1);
}
