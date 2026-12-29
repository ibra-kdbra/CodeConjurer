#version 330 core
uniform vec3 eye, toSun, haze;
uniform vec2 heights;  // lowest and highest point of the ground
uniform bool painted, grey;

in vec3 place, normal;
out vec4 colour;

void main() {
  vec3 n = normalize(normal);
  float high = (place.y - heights.x) / (heights.y - heights.x);
  if (grey) {
    colour = vec4(vec3(high), 1);
    return;
  }
  vec3 paint = vec3(0.55, 0.53, 0.50);
  if (painted) {
    // From the valley to the top: moss, meadow, heather, rock, snow.
    paint = vec3(0.16, 0.25, 0.13);
    paint = mix(paint, vec3(0.36, 0.45, 0.17), smoothstep(0.08, 0.25, high));
    paint = mix(paint, vec3(0.45, 0.36, 0.28), smoothstep(0.35, 0.50, high));
    paint = mix(paint, vec3(0.42, 0.41, 0.42), smoothstep(0.55, 0.65, high));
    paint = mix(paint, vec3(0.93, 0.95, 0.98), smoothstep(0.72, 0.82, high));
    paint = mix(paint, vec3(0.40, 0.37, 0.34), smoothstep(0.80, 0.65, n.y));  // steep ground is bare
  }
  vec3 light = paint * (vec3(0.18, 0.22, 0.30) + vec3(1.05, 0.98, 0.85) * max(dot(n, toSun), 0.0));
  light = pow(light, vec3(1.0 / 2.2));
  float far = 1.0 - exp(-distance(eye, place) * 0.0011);
  colour = vec4(mix(light, haze, far), 1);
}
