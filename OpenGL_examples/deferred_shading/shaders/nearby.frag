#version 330 core
#include "lamps.glsl"
uniform sampler2D positions, normals, colours;
flat in int lamp;
out vec4 light;

void main() {
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  vec4 normal = texelFetch(normals, pixel, 0);
  if (normal.w < 0.5 || normal.w > 1.5) discard;  // nothing there, or a lamp
  light = vec4(lampLight(lampPlaces[lamp], lampColours[lamp], texelFetch(positions, pixel, 0).xyz, normal.xyz,
                         texelFetch(colours, pixel, 0).rgb), 0);
}
