uniform vec3 haze;

vec3 meadowLight(vec3 paint, vec3 normal, float way) {
  float facing = max(dot(normal, normalize(vec3(-0.5, 0.75, 0.4))), 0.0);
  vec3 light = paint * (vec3(0.30, 0.36, 0.42) + vec3(1.15, 1.05, 0.85) * facing);
  return mix(pow(light, vec3(1.0 / 2.2)), haze, smoothstep(20.0, 75.0, way) * 0.8);
}
