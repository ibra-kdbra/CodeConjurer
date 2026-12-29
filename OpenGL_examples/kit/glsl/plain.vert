#version 330 core
// One colour without light: small marks such as the place of a lamp.
uniform mat4 clipFromModel;
layout(location = 0) in vec3 position;

void main() { gl_Position = clipFromModel * vec4(position, 1); }
