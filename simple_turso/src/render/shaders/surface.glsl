#include "common.glsl"
#ifdef VERTEX
uniform mat4 u_matrix;
out vec3 v_position;
out vec3 v_normal;
out vec4 v_tangent;
out vec2 v_uv;
flat out float v_fade;
void main() {
  mat4x3 world = object_matrix();
  mat3 linear = mat3(world[0], world[1], world[2]);
  float side = dot(linear[0], cross(linear[1], linear[2])) < 0.0 ? -1.0 : 1.0;
  mat3 normals = mat3(cross(linear[1], linear[2]), cross(linear[2], linear[0]), cross(linear[0], linear[1]));
  v_position = world * vec4(a_position, 1.0);
  v_normal = normals * a_normal * side;
  v_tangent = vec4(linear * a_tangent.xyz, a_tangent.w * side);
  v_uv = a_uv;
  v_fade = i_x.w;
  gl_Position = u_matrix * vec4(v_position, 1.0);
}
#endif
#ifdef FRAGMENT
#include "light.glsl"
in vec3 v_position;
in vec3 v_normal;
in vec4 v_tangent;
in vec2 v_uv;
flat in float v_fade;
layout(location = 0) out vec4 o_color;
layout(location = 1) out vec4 o_normal;
uniform sampler2D u_picture;
uniform sampler2D u_bumps;
uniform vec4 u_color;       // with alpha
uniform vec4 u_specular;    // with shininess
uniform vec3 u_glow;
uniform vec3 u_ambient;
uniform vec2 u_repeat;
uniform int u_lit;
uniform int u_mode;         // the blending: 0 replace, 1 alpha, 2 add, 3 multiply
uniform vec4 u_fog;         // colour, on
uniform vec2 u_fog_range;

void main() {
  if (v_fade < 1.0) {
    // Fading out as a fine pattern of holes needs no sorting.
    ivec2 p = ivec2(gl_FragCoord.xy) & 3;
    int order[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    if (v_fade * 16.0 <= float(order[p.y * 4 + p.x]) + 0.5) discard;
  }
  vec2 uv = v_uv * u_repeat;
  vec4 base = texture(u_picture, uv) * u_color;
  float turned = gl_FrontFacing ? 1.0 : -1.0;
  vec3 flat_normal = normalize(v_normal) * turned;
  vec3 normal = flat_normal;
  vec3 tangent = v_tangent.xyz - flat_normal * dot(flat_normal, v_tangent.xyz);
  vec3 bump = (texture(u_bumps, uv).xyz * 255.0 - 128.0) / 127.0;
  if (dot(tangent, tangent) > 1e-12) {
    tangent = normalize(tangent);
    vec3 up = cross(flat_normal, tangent) * v_tangent.w * turned;
    normal = normalize(tangent * bump.x + up * bump.y + flat_normal * bump.z);
  }
  vec3 color = base.rgb + u_glow;
  if (u_lit != 0) {
    vec3 diffuse, specular;
    all_lights(v_position, normal, flat_normal, u_specular.w, diffuse, specular);
    color = base.rgb * (u_ambient + diffuse) + u_specular.rgb * specular + u_glow;
  }
  if (u_fog.w > 0.5) {
    float part = clamp((distance(v_position, u_eye) - u_fog_range.x) / max(u_fog_range.y - u_fog_range.x, 1e-6), 0.0, 1.0);
    // Added light disappears in fog; a factor tends to 1.
    vec3 far = u_mode == 2 ? vec3(0.0) : (u_mode == 3 ? vec3(1.0) : u_fog.rgb);
    color = mix(color, far, part);
  }
  o_color = vec4(color, base.a);
  o_normal = vec4(flat_normal * 0.5 + 0.5, 1.0);
}
#endif
