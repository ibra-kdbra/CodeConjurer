#version 330 core
uniform bool simple;
in vec3 place, tint;
layout(location = 0) out vec4 storedPlace;  // the light itself when everything is drawn in one step
layout(location = 1) out vec4 storedNormal;
layout(location = 2) out vec4 storedColour;

void main() {
  vec3 paint = clamp(tint * 0.6 + 0.1, 0.0, 1.0);
  storedPlace = simple ? vec4(paint * 2.0, 1) : vec4(place, 1);
  storedNormal = vec4(0, 0, 0, 2);
  storedColour = vec4(paint, 1);
}
