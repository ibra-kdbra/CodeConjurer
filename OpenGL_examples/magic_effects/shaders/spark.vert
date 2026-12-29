#version 330 core
// Each piece of the path becomes a strip that faces the eye.
uniform mat4 clipFromWorld;
uniform vec3 eye;

layout(location = 4) in vec3 from;
layout(location = 5) in vec3 to;
layout(location = 6) in vec2 widthAndLight;
out float across;
out float strength;

void main() {
  vec3 place = (gl_VertexID & 1) == 0 ? from : to;
  across = gl_VertexID < 2 ? -1.0 : 1.0;
  vec3 side = normalize(cross(to - from, eye - place));
  strength = widthAndLight.y;
  gl_Position = clipFromWorld * vec4(place + side * across * widthAndLight.x, 1);
}
