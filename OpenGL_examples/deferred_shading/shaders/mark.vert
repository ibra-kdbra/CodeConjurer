#version 330 core
// A small ball at the place of every lamp.
uniform mat4 clipFromWorld;
uniform vec4 lampPlaces[48];
uniform vec3 lampColours[48];
layout(location = 0) in vec3 position;
out vec3 place, tint;

void main() {
  tint = lampColours[gl_InstanceID];
  place = lampPlaces[gl_InstanceID].xyz + position * 0.06;
  gl_Position = clipFromWorld * vec4(place, 1);
}
