# shadow_mapping

Ten columns stand around a stone ball, some of them joined by beams, and everything throws shadows. Keys choose one of
four lights, two of which move, and one of seven ways to read the shadow.

![shadow_mapping](../doc/shadow_mapping.png)

## How it works

A place is in the shadow if the light sees something else in front of it. So the scene is drawn twice:

1. **From the place of the light.** Only the depths are kept: for every direction the distance of the first surface.
   This is the shadow map (`courtyard.h`).
2. **From the camera.** For every pixel `shadow.glsl` calculates where the place would appear in the map. If the map
   knows a smaller depth there, something is in front of it.

The map has a limited number of pixels, 512 x 512 at the start. That is little on purpose, because the ways of reading
it differ most then:

| Key | Method |
|---|---|
| `R` | the nearest map pixel decides: steps |
| `T` | the answers of the four nearest pixels are blended |
| `Y` | mean of 3 x 3 answers: ten grades |
| `U` | mean of a square of 3 x 3 map pixels that moves smoothly |
| `F` | the same with 7 x 7: a wide soft edge, 64 lookups |
| `G` | nearly the same picture as `U` with four lookups: the card compares and blends 2 x 2 pixels in one step |

What is blended are the *answers*, never the depths. The mean of two depths is a place where nothing is.

**No stripes, no gaps.** A map pixel holds the depth in its middle, but the place that asks lies beside it. On a
slanted surface the two differ, and the surface would shade itself in stripes. The usual cure subtracts a constant
from the depth; then shadows begin at a distance from the foot of the thing that throws them. Here the shader
calculates which depth the surface *itself* has in the middle of the map pixel and compares that. Both faults
disappear together.

## Worth trying

Compare `R`, `T` and `F` at the edge of a shadow, then press `H` for a map with sixteen times as many pixels.

## Start

In the main folder:

```
./build shadow_mapping
shadow_mapping/build/shadow_mapping
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
shadow_mapping/build/shadow_mapping --render doc/shadow_mapping.png --size 480x270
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
  V         light 1 (at the start)
  B         light 2 (moving)
  N         light 3
  M         light 4 (moving)
Shadow map
  H         map of 512x512 / map of 2048x2048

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

The map covers a circle of 13 units around the middle; places outside are always lit. The edge of a shadow is equally
soft everywhere, while a real one gets softer with the distance from the thing that throws it.

## Literature

- [L. Williams: Casting curved shadows on curved surfaces, 1978](https://doi.org/10.1145/965139.807402): the shadow map
- [ARB_shadow](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_shadow.txt): comparison by the card
