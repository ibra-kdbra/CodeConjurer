// Light of the fire on a place: it comes from a point in the flames and flickers.
uniform float time;

vec3 firelight(vec3 place) {
  vec3 way = vec3(0.1 * sin(time * 9.0), 1.0, 0.1 * cos(time * 7.0)) - place;
  float flicker = 0.85 + 0.10 * sin(time * 11.0) + 0.05 * sin(time * 23.0 + 1.0);
  return vec3(1.0, 0.46, 0.14) * 5.0 * flicker / (0.6 + dot(way, way));
}
