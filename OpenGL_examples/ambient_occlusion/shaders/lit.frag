#version 330 core
uniform sampler2D darkening;
uniform bool used, alone;

in vec3 normal, paint;
out vec4 colour;

void main() {
  float open = used ? texelFetch(darkening, ivec2(gl_FragCoord.xy), 0).r : 1.0;
  if (alone) {
    colour = vec4(vec3(open), 1);
    return;
  }
  vec3 n = normalize(normal);
  vec3 sky = mix(vec3(0.50, 0.50, 0.48), vec3(0.72, 0.78, 0.86), 0.5 + 0.5 * n.y) * open * open;
  vec3 sun = vec3(0.34, 0.31, 0.25) * max(dot(n, normalize(vec3(0.5, 1.0, 0.8))), 0.0);
  colour = vec4(pow(paint * (sky + sun), vec3(1.0 / 2.2)), 1);
}
