# volumetric_light

The courtyard of `shadow_mapping` in a low layer of fog. The sun shines between the columns and makes visible beams;
behind the columns the fog is dark.

![volumetric_light](../doc/volumetric_light.png)

## How it works

We see a beam of light because something in the air sends a part of it to the eye. For each pixel `beams.frag` walks
along the view ray through the fog and asks at each step:

1. **How dense is the fog here?** It is densest at the ground and ends 4.6 units above it. Only this part of the ray
   is walked.
2. **Does the sun reach this place?** The shadow map knows the answer, the same map that gives the shadows on the
   ground. A place in the light sends warm light to the eye, a place in the shadow only a little blue.
3. **How much of that arrives?** The fog between the place and the eye takes away a part, and it also dims the surface
   behind it.

The light of the fog and the rest of the light behind it are added as amounts of light. So the shader first turns the
picture without fog back from values for the screen (gamma 2.2) into light, and the sum into a value again.

The walk ends at the first visible surface. Its depth is drawn before, without colours.

**Few steps, no bands.** With 48 steps for each ray the steps would be visible as bands. Each pixel starts its walk a
little earlier or later than its neighbours. The bands turn into a fine grain that the eye accepts more easily.

**Against the light the beams are brighter**, because fog sends most of the light on in almost the same direction.

## Worth trying

Press `O` to see the scene without the beams. Press `-` several times and look at the grain, then `+`. The keys for
shadow, light and map work as in `shadow_mapping`.

## Start

In the main folder:

```
./build volumetric_light
volumetric_light/build/volumetric_light
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
volumetric_light/build/volumetric_light --render doc/volumetric_light.png --size 480x270
```

## Keys

```
Shadow
  E         no shadow
  R         raw
  T         interpolated
  Y         mean of 3x3
  U         3x3 interpolated (at the start)
  F         7x7 interpolated
  G         3x3 fast
Light
  V         light 1
  B         light 2 (moving)
  N         light 3
  M         light 4 (moving) (at the start)
Shadow map
  H         map of 512x512 / map of 2048x2048
Beams
  O         beams / no beams
Steps along each view ray
  -         fewer steps
  +         more steps

Camera
  W S A D               forward, back, left, right
  PageUp PageDown       up, down
  I K J L               look up, down, left, right
  Up Down Left Right    look up, down, left, right
  Shift                 five times the speed
  Home                  start view
  left button           drag to turn the view
  wheel                 forward, back

All examples
  Space     stop / go on
  F1        this list
  F2        always show the mode
  F3        pictures per second
  F5        load the shaders again (with --shaders)
  F12       save the picture
  Escape    end
```

## Limits

The time grows with the number of steps; more than 64 steps may be slow on a small graphics card. The seven ways of
reading the shadow change only the shadows on surfaces; the beams always use the nearest map pixel. Outside the map
the fog is lit everywhere. The fog itself takes no light away from the sun on its way down.

## Literature

- [N. L. Max: Atmospheric illumination and shadows, 1986](https://doi.org/10.1145/15886.15899): beams from shadows in fog
- [L. G. Henyey, J. L. Greenstein: Diffuse radiation in the Galaxy, 1941](https://doi.org/10.1086/144246): how much light goes on forward
