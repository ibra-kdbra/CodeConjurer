#version 330 core
uniform vec3 toSun, eye, haze;
uniform bool shadow;

in vec3 place, normal, tint;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  if (dot(n, eye - place) < 0.0) n = -n;  // leaves have two sides
  vec3 light = tint * (vec3(0.30, 0.34, 0.40) + vec3(1.0, 0.94, 0.80) * max(dot(n, toSun) * 0.8 + 0.2, 0.0));
  float far = smoothstep(18.0, 80.0, distance(eye, place));
  if (shadow) {
    light = vec3(0.42, 0.52, 0.24) * vec3(0.34, 0.38, 0.44);  // the ground without the sun
    far = 0.0;
  }
  colour = vec4(mix(pow(light, vec3(1.0 / 2.2)), haze, far), 1);
}
