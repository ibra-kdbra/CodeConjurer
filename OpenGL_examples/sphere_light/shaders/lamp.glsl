// The light that a place of a surface sends to the eye. Called by the vertex shader and by the
// fragment shader: the formula is the same, only the number of places differs.
uniform vec3 lampPlace, lampAim, eye, paint;
uniform bool spot, shiny;

vec3 lampLight(vec3 place, vec3 normal) {
  vec3 toLamp = lampPlace - place;
  float distance2 = dot(toLamp, toLamp);
  toLamp /= sqrt(distance2);

  float strength = 6.0 / (2.0 + distance2);
  if (spot) {  // full strength inside 19 degrees, nothing outside 27
    float away = dot(-toLamp, lampAim);
    strength *= smoothstep(cos(radians(27.0)), cos(radians(19.0)), away);
  }

  float facing = max(dot(normal, toLamp), 0.0);
  vec3 light = paint * (0.06 + facing * strength);  // a matt surface sends light in all directions
  if (shiny && facing > 0.0) {
    // A mirror-like part: strongest where the normal is halfway between lamp and eye.
    vec3 halfway = normalize(toLamp + normalize(eye - place));
    light += vec3(0.5) * strength * pow(max(dot(normal, halfway), 0.0), 60.0);
  }
  return pow(light / (1.0 + light), vec3(1.0 / 2.2)) * 1.1;
}
