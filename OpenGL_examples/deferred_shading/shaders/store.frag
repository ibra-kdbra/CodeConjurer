#version 330 core
// Three pictures at once: where the surface is, how it is turned, and what colour it has.
in vec3 place, normal, paint;
layout(location = 0) out vec4 storedPlace;
layout(location = 1) out vec4 storedNormal;  // w: 1 a surface, 2 a lamp that shines by itself, 0 nothing
layout(location = 2) out vec4 storedColour;

void main() {
  storedPlace = vec4(place, 1);
  storedNormal = vec4(normalize(normal), 1);
  storedColour = vec4(paint, 1);
}
