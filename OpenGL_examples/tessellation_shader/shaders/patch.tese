#version 400 core
// Runs once for each new corner. gl_TessCoord says where in the patch it lies.
layout(triangles, equal_spacing, ccw) in;
uniform mat4 clipFromWorld;
uniform float time;

in vec3 placed[];
out vec3 place, normal;

void main() {
  vec2 p = gl_TessCoord.x * placed[0].xz + gl_TessCoord.y * placed[1].xz + gl_TessCoord.z * placed[2].xz;
  // Two waves, one along each axis. The slope of a sine is a cosine, so the normal is exact.
  float a = 0.95 * p.x + 0.9 * time, b = 1.25 * p.y - 0.7 * time;
  float height = 0.55 * sin(a) + 0.35 * sin(b);
  place = vec3(p.x, height, p.y);
  normal = normalize(vec3(-0.55 * 0.95 * cos(a), 1.0, -0.35 * 1.25 * cos(b)));
  gl_Position = clipFromWorld * vec4(place, 1);
}
