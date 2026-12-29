#version 330 core
uniform mat4 clipFromWorld;
uniform float keep;  // 1: only above the water, -1: only below, 0: everything

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 direction;
layout(location = 3) in vec3 colour;
out vec3 place, normal, paint;
out float gl_ClipDistance[1];

void main() {
  place = position;
  normal = direction;
  paint = colour;
  // A little more than half: the waves move the place that is looked up, and there has to be something.
  gl_ClipDistance[0] = keep == 0.0 ? 1.0 : keep * position.y + 0.08;
  gl_Position = clipFromWorld * vec4(position, 1);
}
