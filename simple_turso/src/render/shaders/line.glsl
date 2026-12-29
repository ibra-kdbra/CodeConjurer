// Lines and the boxes of occlusion queries.
#ifdef VERTEX
layout(location = 0) in vec3 a_position;
uniform mat4 u_matrix;
void main() { gl_Position = u_matrix * vec4(a_position, 1.0); }
#endif
#ifdef FRAGMENT
layout(location = 0) out vec4 o_color;
layout(location = 1) out vec4 o_normal;
uniform vec3 u_color;
void main() {
  o_color = vec4(u_color, 1.0);
  o_normal = vec4(0.5, 0.5, 0.5, 1.0);
}
#endif
