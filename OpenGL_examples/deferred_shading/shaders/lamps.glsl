// Light of one lamp that a surface sends to the eye. Both ways of drawing use it.
uniform vec4 lampPlaces[48];  // w: how far the light reaches
uniform vec3 lampColours[48];
uniform vec3 eye;

vec3 lampLight(vec4 lamp, vec3 tint, vec3 place, vec3 normal, vec3 paint) {
  vec3 way = lamp.xyz - place;
  float far = length(way);
  if (far >= lamp.w) return vec3(0);
  way /= far;
  float facing = dot(normal, way);
  if (facing <= 0.0) return vec3(0);
  // Falls like 1 / distance^2 near the lamp and reaches zero exactly at the end of its range.
  float rest = 1.0 - pow(far / lamp.w, 4.0);
  float strength = rest * rest / (0.25 + far * far);
  vec3 halfway = normalize(way + normalize(eye - place));
  return tint * strength * (paint * facing + 0.6 * pow(max(dot(normal, halfway), 0.0), 90.0));
}


