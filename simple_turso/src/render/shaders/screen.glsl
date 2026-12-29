// Passes over a rectangle of the screen: the finished picture with ambient occlusion, text, and shadow maps in a corner.
#ifdef VERTEX
out vec2 v_uv;
uniform vec4 u_rect;  // left, bottom, right, top in the unit square of the screen
uniform int u_turn;   // 1: the picture has its rows from the top
void main() {
  vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  v_uv = u_turn != 0 ? vec2(corner.x, 1.0 - corner.y) : corner;
  gl_Position = vec4(mix(u_rect.xy, u_rect.zw, corner) * 2.0 - 1.0, 0.0, 1.0);
}
#endif
#ifdef FRAGMENT
in vec2 v_uv;
out vec4 o_color;
uniform sampler2D u_image;
#ifdef OCCLUSION
uniform sampler2D u_depth;
uniform sampler2D u_normals;
uniform mat4 u_projection;
uniform mat4 u_inverse;
uniform mat3 u_view;
uniform float u_radius;

vec3 view_point(vec2 uv, float depth) {
  vec4 p = u_inverse * vec4(vec3(uv, depth) * 2.0 - 1.0, 1.0);
  return p.xyz / p.w;
}

// The share of nearby places that lie above the plane of the surface: nothing does for a flat wall.
float openness() {
  float depth = texture(u_depth, v_uv).x;
  if (depth >= 1.0) return 1.0;
  vec3 p = view_point(v_uv, depth);
  vec3 n = normalize(u_view * (texture(u_normals, v_uv).xyz * 2.0 - 1.0));
  float turn = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.2831853;
  float covered = 0.0;
  const int count = 16;
  for (int i = 0; i < count; ++i) {
    float t = (float(i) + 0.5) / float(count);
    float angle = turn + float(i) * 2.399963;
    vec3 side = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
    vec3 other = cross(n, side);
    vec3 at = p + (side * cos(angle) * sqrt(1.0 - t) + other * sin(angle) * sqrt(1.0 - t) + n * sqrt(t)) * u_radius * (0.15 + 0.85 * t);
    vec4 clip = u_projection * vec4(at, 1.0);
    if (clip.w <= 0.0) continue;
    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
    float there = texture(u_depth, uv).x;
    if (there >= 1.0) continue;
    vec3 away = view_point(uv, there) - p;
    float reach = length(away);
    if (reach < u_radius * 1.5 && dot(away, n) > u_radius * 0.08 && away.z < (at - p).z) covered += 1.0;
  }
  return 1.0 - 0.8 * covered / float(count);
}
#endif
void main() {
  vec4 color = texture(u_image, v_uv);
#ifdef MAPS
  color = vec4(vec3(pow(color.r, 8.0)), 1.0);
#endif
#ifdef OCCLUSION
  color.rgb *= openness();
#endif
  o_color = color;
}
#endif
