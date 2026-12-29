# terrain_camera

Hills with meadows in the valleys, rock and snow at the top. The sun circles. Fly over the land or walk on it.

![terrain_camera](../doc/terrain_camera.png)

## How it works

**The ground is a function.** `kit/noise.cpp` gives a smooth random value for every place in the plane. One such
pattern alone looks like a rolling blanket. Six of them are added, each twice as fine and half as strong as the one
before: large hills, small hills, stones. Squaring the sum makes the valleys flat and the tops steep.

**The mesh** has 512 x 512 points. The normal of a point comes from the heights of its four neighbours: it leans away
from the direction in which the ground rises.

**Walking** means that the height of the camera is not free any more. `walker.h` puts it half a unit above the ground
after every step. "The ground" has to be the drawn triangle, not the smooth function between the points; otherwise the
eye would dip into the ground on hill tops. So the walker finds the cell of the grid, then the triangle of the cell,
and calculates the height on it. The border cannot be crossed, because the walker stops two units before the wall.

**The colour** depends on the height, and steep ground is bare rock whatever its height is.

## Worth trying

Press `N` and walk. The change from flying to walking keeps the place on the map; only the height changes. `T` shows
the bare heights as grey values, `X` shows the shape without the colours.

## Start

In the main folder:

```
./build terrain_camera
terrain_camera/build/terrain_camera
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
terrain_camera/build/terrain_camera --render doc/terrain_camera.png --size 480x270
```

## Keys

```
Movement
  N         walking
  M         flying (at the start)
Sun
  V         sun moves (at the start)
  B         sun stands still
Colour
  Z         colour by height (at the start)
  X         one colour
Height
  T         height as grey value
  Y         with light (at the start)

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

All 522242 triangles are drawn all the time, also the ones behind the camera; `lod_terrain` does it with far fewer.
Hills throw no shadows. Another land appears with `--seed N`.

## Literature

- [K. Perlin: An image synthesizer, 1985](https://doi.org/10.1145/325165.325247): noise and sums of it
- [F. K. Musgrave, C. E. Kolb, R. S. Mace: The synthesis and rendering of eroded fractal terrains, 1989](https://doi.org/10.1145/74334.74337)
