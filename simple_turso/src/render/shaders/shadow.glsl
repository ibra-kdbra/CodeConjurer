#include "common.glsl"
#ifdef VERTEX
uniform mat4 u_matrix;
void main() { gl_Position = u_matrix * vec4(object_matrix() * vec4(a_position, 1.0), 1.0); }
#endif
#ifdef FRAGMENT
void main() {}
#endif
