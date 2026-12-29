#version 330 core
// A box around the reach of lamp number gl_InstanceID.
uniform mat4 clipFromWorld;
uniform vec4 lampPlaces[48];
layout(location = 0) in vec3 position;
flat out int lamp;

void main() {
  lamp = gl_InstanceID;
  gl_Position = clipFromWorld * vec4(lampPlaces[lamp].xyz + position * lampPlaces[lamp].w, 1);
}
