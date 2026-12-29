#version 330 core
// Turns each point into a strip of seven corners.
#include "blade.glsl"
layout(points) in;
layout(triangle_strip, max_vertices = 7) out;
uniform mat4 clipFromWorld;

flat in int blade[];
out vec3 place, normal, paint;

void main() {
  for (int i = 0; i < 7; ++i) {
    Corner corner = bladeCorner(blade[0], i);
    place = corner.place;
    normal = corner.normal;
    paint = corner.paint;
    gl_Position = clipFromWorld * vec4(place, 1);
    EmitVertex();
  }
  EndPrimitive();
}
