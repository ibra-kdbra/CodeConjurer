#version 400 core
uniform vec3 eye;
uniform bool wire;

in vec3 place, normal;
out vec4 colour;

void main() {
  if (wire) {
    colour = vec4(0.10, 0.22, 0.36, 1);
    return;
  }
  vec3 n = normalize(normal), toLight = normalize(vec3(-0.6, 0.7, 0.35)), toEye = normalize(eye - place);
  if (dot(n, toEye) < 0.0) n = -n;
  vec3 paint = mix(vec3(0.10, 0.36, 0.46), vec3(0.86, 0.56, 0.24), smoothstep(-0.8, 0.8, place.y));
  float facing = max(dot(n, toLight), 0.0);
  float gloss = facing > 0.0 ? pow(max(dot(n, normalize(toLight + toEye)), 0.0), 70.0) : 0.0;
  colour = vec4(pow(paint * (0.16 + 0.95 * facing) + 0.35 * gloss, vec3(1.0 / 2.2)), 1);
}
