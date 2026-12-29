// The sum over all lights of one point of a surface.
uniform samplerBuffer u_lights;    // four texels per light
uniform usamplerBuffer u_tiles;    // place and number
uniform usamplerBuffer u_indices;
uniform samplerBuffer u_faces;     // six texels per face of a shadow map
uniform sampler2DShadow u_atlas;
uniform ivec3 u_grid;              // pixels per tile, columns, rows
uniform ivec2 u_suns;              // place of the first directional light, number
uniform int u_soft;
uniform vec3 u_eye;
uniform vec3 u_forward;

float lit_part(int face, vec3 position, vec3 normal, float distance_along) {
  vec4 place = texelFetch(u_faces, face * 6 + 4);   // x, y, size in parts of the atlas, 1 if directional
  vec4 extra = texelFetch(u_faces, face * 6 + 5);   // texel, bias
  mat4 matrix = mat4(texelFetch(u_faces, face * 6), texelFetch(u_faces, face * 6 + 1),
                     texelFetch(u_faces, face * 6 + 2), texelFetch(u_faces, face * 6 + 3));
  float texel = extra.x * (place.w > 0.5 ? 1.0 : distance_along);
  vec4 clip = matrix * vec4(position + normal * texel * extra.y * 1.5, 1.0);
  if (clip.w <= 0.0) return 1.0;
  vec3 point = clip.xyz / clip.w * 0.5 + 0.5;
  if (point.z >= 1.0) return 1.0;
  float one = 1.0 / float(textureSize(u_atlas, 0).x);
  vec2 low = place.xy + vec2(0.5 * one);
  vec2 high = place.xy + vec2(place.z - 0.5 * one);
  vec2 centre = place.xy + point.xy * place.z;
  // How the depth of the surface itself changes across the face, so that samples beside the middle do not shade it.
  vec3 first = normalize(cross(normal, abs(normal.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0)));
  vec4 one_step = matrix * vec4(position + first * texel, 1.0);
  vec4 other_step = matrix * vec4(position + cross(normal, first) * texel, 1.0);
  vec4 here = matrix * vec4(position, 1.0);
  vec3 a = one_step.xyz / one_step.w - here.xyz / here.w;
  vec3 b = other_step.xyz / other_step.w - here.xyz / here.w;
  float area = a.x * b.y - a.y * b.x;
  vec2 slope = abs(area) > 1e-20 ? vec2(a.z * b.y - b.z * a.y, b.z * a.x - a.z * b.x) / area : vec2(0.0);
  int reach = u_soft != 0 ? 3 : 1;
  float step = u_soft != 0 ? 1.4 * one : 0.6 * one;
  float sum = 0.0;
  for (int y = -reach; y <= reach; y += 2 - u_soft) {
    for (int x = -reach; x <= reach; x += 2 - u_soft) {
      vec2 at = clamp(centre + vec2(x, y) * step, low, high);
      // Only nearer: a surface that turns away must not reach behind what throws the shadow.
      float depth = point.z + min(dot(slope, (at - centre) / place.z), 0.02);
      sum += texture(u_atlas, vec3(at, depth));
    }
  }
  float side = float(u_soft != 0 ? 2 * reach + 1 : reach + 1);
  return sum / (side * side);
}

void add_light(int light, vec3 position, vec3 normal, vec3 flat_normal, vec3 view, float shininess, inout vec3 diffuse, inout vec3 specular) {
  vec4 a = texelFetch(u_lights, light * 4);       // position, range
  vec4 b = texelFetch(u_lights, light * 4 + 1);   // colour, specular
  vec4 c = texelFetch(u_lights, light * 4 + 2);   // direction, cosine of the cone
  vec4 d = texelFetch(u_lights, light * 4 + 3);   // kind, first face, strength of the shadow
  int kind = int(d.x);
  vec3 to;
  float strength = 1.0;
  float away = 0.0;
  if (kind == 2) {
    to = -c.xyz;
  } else {
    to = a.xyz - position;
    away = length(to);
    if (away >= a.w || away <= 0.0) return;
    to /= away;
    strength = 1.0 - (away / a.w) * (away / a.w);
    if (kind == 1) strength *= clamp((dot(-to, c.xyz) - c.w) / max(1.0 - c.w, 1e-6), 0.0, 1.0);
  }
  float facing = dot(normal, to);
  if (facing <= 0.0 || strength <= 0.0) return;
  int face = int(d.y);
  if (face >= 0) {
    float along = 0.0;
    vec3 from = position - a.xyz;
    bool covered = true;
    if (kind == 0) {
      vec3 size = abs(from);
      int axis = size.x >= size.y && size.x >= size.z ? 0 : (size.y >= size.z ? 1 : 2);
      face += axis * 2 + (from[axis] < 0.0 ? 1 : 0);
      along = size[axis];
    } else if (kind == 1) {
      along = dot(from, c.xyz);
    } else {
      float depth = dot(position - u_eye, u_forward);
      if (depth > texelFetch(u_faces, face * 6 + 5).z) face += 1;
      covered = depth <= texelFetch(u_faces, face * 6 + 5).z;
    }
    if (covered) strength *= mix(1.0, lit_part(face, position, flat_normal, along), d.z);
  }
  diffuse += b.rgb * (strength * facing);
  vec3 middle = normalize(to + view);
  specular += b.rgb * (strength * b.w * pow(max(dot(normal, middle), 1e-6), max(shininess, 1e-4)));
}

void all_lights(vec3 position, vec3 normal, vec3 flat_normal, float shininess, out vec3 diffuse, out vec3 specular) {
  diffuse = vec3(0.0);
  specular = vec3(0.0);
  vec3 view = normalize(u_eye - position);
  ivec2 cell = min(ivec2(gl_FragCoord.xy) / u_grid.x, u_grid.yz - 1);
  uvec2 tile = texelFetch(u_tiles, cell.y * u_grid.y + cell.x).xy;
  for (uint i = 0u; i < tile.y; ++i) {
    add_light(int(texelFetch(u_indices, int(tile.x + i)).x), position, normal, flat_normal, view, shininess, diffuse, specular);
  }
  for (int i = 0; i < u_suns.y; ++i) add_light(u_suns.x + i, position, normal, flat_normal, view, shininess, diffuse, specular);
}
