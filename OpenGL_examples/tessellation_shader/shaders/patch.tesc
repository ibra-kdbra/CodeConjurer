#version 400 core
// Runs once for each corner of a patch and decides how finely the patch is divided.
layout(vertices = 3) out;
uniform vec3 eye;
uniform int fixedLevel;  // 0: by distance

in vec3 corner[];
out vec3 placed[];

// The level of an edge depends only on the edge. The patch on its other side finds the same level, so
// the points on both sides are the same and there is no gap.
float levelOf(vec3 a, vec3 b) {
  if (fixedLevel > 0) return float(fixedLevel);
  return clamp(200.0 / (1.0 + pow(distance(eye, (a + b) * 0.5), 1.4)), 2.0, 40.0);
}

void main() {
  placed[gl_InvocationID] = corner[gl_InvocationID];
  if (gl_InvocationID == 0) {
    // Edge number i lies opposite to corner number i.
    gl_TessLevelOuter[0] = levelOf(corner[1], corner[2]);
    gl_TessLevelOuter[1] = levelOf(corner[2], corner[0]);
    gl_TessLevelOuter[2] = levelOf(corner[0], corner[1]);
    gl_TessLevelInner[0] = max(max(gl_TessLevelOuter[0], gl_TessLevelOuter[1]), gl_TessLevelOuter[2]);
  }
}
