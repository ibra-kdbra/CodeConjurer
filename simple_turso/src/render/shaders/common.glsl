// The transformation of a vertex, shared by the picture and the shadow maps.
#ifdef VERTEX
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_tangent;
layout(location = 4) in uvec4 a_bones;
layout(location = 5) in vec4 a_weights;
layout(location = 6) in vec4 i_x;       // the axes and the origin of the object, w of i_x: fade
layout(location = 7) in vec4 i_y;       // w: place of its first bone, or -1
layout(location = 8) in vec4 i_z;
layout(location = 9) in vec4 i_origin;
uniform samplerBuffer u_bones;

mat4x3 object_matrix() {
  mat4x3 world = mat4x3(i_x.xyz, i_y.xyz, i_z.xyz, i_origin.xyz);
  if (i_y.w < 0.0) return world;
  mat4x3 skin = mat4x3(0.0);
  for (int k = 0; k < 4; ++k) {
    int at = (int(i_y.w) + int(a_bones[k])) * 4;
    skin += a_weights[k] * mat4x3(texelFetch(u_bones, at).xyz, texelFetch(u_bones, at + 1).xyz,
                                  texelFetch(u_bones, at + 2).xyz, texelFetch(u_bones, at + 3).xyz);
  }
  return mat4x3(world * vec4(skin[0], 0.0), world * vec4(skin[1], 0.0), world * vec4(skin[2], 0.0), world * vec4(skin[3], 1.0));
}
#endif
