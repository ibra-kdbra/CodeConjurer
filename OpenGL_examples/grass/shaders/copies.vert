#version 330 core
// One call draws many copies of a strip with seven corners; gl_InstanceID is the number of the copy.
#include "blade.glsl"
uniform mat4 clipFromWorld;
out vec3 place, normal, paint;

void main() {
  Corner corner = bladeCorner(gl_InstanceID, gl_VertexID);
  place = corner.place;
  normal = corner.normal;
  paint = corner.paint;
  gl_Position = clipFromWorld * vec4(place, 1);
}
