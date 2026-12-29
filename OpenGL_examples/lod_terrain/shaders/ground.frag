#version 330 core
uniform vec3 eye, toSun, haze;
uniform sampler2D normals;
uniform float extent;
uniform bool wire;

in vec3 place;
in vec2 gridPlace;
in float level;
out vec4 colour;

void main() {
  if (wire) {  // a colour for each ring
    float hue = level * 2.4;
    colour = vec4(0.45 + 0.4 * cos(hue + vec3(0.0, 2.1, 4.2)) - 0.15, 1);
    return;
  }
  vec3 n = normalize(texture(normals, (gridPlace + 0.5) / (extent + 1.0)).xyz);
  vec3 paint = mix(vec3(0.23, 0.30, 0.15), vec3(0.45, 0.42, 0.26), smoothstep(5.0, 35.0, place.y));
  paint = mix(paint, vec3(0.47, 0.43, 0.41), smoothstep(0.86, 0.70, n.y));
  paint = mix(paint, vec3(0.92, 0.94, 0.97), smoothstep(48.0, 62.0, place.y) * smoothstep(0.55, 0.75, n.y));
  if (level < -0.5) paint = vec3(0.36, 0.33, 0.31);
  vec3 light = paint * (vec3(0.17, 0.20, 0.27) + vec3(1.05, 0.97, 0.85) * max(dot(n, toSun), 0.0));
  float far = 1.0 - exp(-distance(eye, place) * 0.0008);
  colour = vec4(mix(pow(light, vec3(1.0 / 2.2)), haze, far), 1);
}
