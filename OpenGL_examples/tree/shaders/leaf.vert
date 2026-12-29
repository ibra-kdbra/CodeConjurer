#version 330 core
uniform mat4 clipFromWorld;
uniform float time, season;  // season: 0 spring, 1 autumn

layout(location = 0) in vec3 corner;     // the same four for every leaf
layout(location = 4) in vec3 stem;       // from here on: one value for each leaf
layout(location = 5) in vec3 direction;
layout(location = 6) in vec2 sizeAndMoment;
out vec3 place, normal, tint;

void main() {
  // Gusts come and go for the whole tree; within them each leaf swings at its own moment.
  float own = sizeAndMoment.y * 6.2831853;
  float gust = 0.35 + 0.35 * sin(time * 0.9 + stem.x * 0.5) + 0.2 * sin(time * 0.37);
  float swing = gust * sin(time * (4.0 + sizeAndMoment.y * 3.0) + own);

  vec3 ahead = normalize(direction + vec3(0.5, -0.25, 0.1) * gust + vec3(0.2, 0.5, 0.3) * swing);
  vec3 side = normalize(cross(vec3(0.02, 1, 0.03), ahead));
  side = normalize(side + cross(ahead, side) * 0.6 * swing);
  vec3 above = cross(ahead, side);
  place = stem + (side * corner.x + above * corner.y + ahead * corner.z) * sizeAndMoment.x;  // the stem stays
  normal = normalize(above + side * corner.x * 0.8);

  vec3 spring = mix(vec3(0.24, 0.44, 0.10), vec3(0.42, 0.56, 0.14), sizeAndMoment.y);
  vec3 autumn = mix(vec3(0.62, 0.24, 0.07), vec3(0.78, 0.55, 0.12), sizeAndMoment.y);
  tint = mix(spring, autumn, smoothstep(0.55, 0.95, season));
  gl_Position = clipFromWorld * vec4(place, 1);
}
