uniform sampler2D depths;
uniform mat4 viewFromClip;

// Place of the surface behind a point of the picture; the camera is the origin and looks along -z.
vec3 placeAt(vec2 uv) {
  vec4 p = viewFromClip * vec4(vec3(uv, textureLod(depths, uv, 0.0).r) * 2.0 - 1.0, 1);
  return p.xyz / p.w;
}
