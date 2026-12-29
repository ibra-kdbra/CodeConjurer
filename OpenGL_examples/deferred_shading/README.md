# deferred_shading

A hall with columns, balls and boxes in the light of 48 coloured lamps that move.

![deferred_shading](../doc/deferred_shading.png)

## How it works

The simple way asks, for every surface that is drawn, all 48 lamps. Most of the answers are thrown away: many surfaces
are covered by others later, and most lamps are too far away.

The example divides the work into two steps:

1. **Store** (`store.frag`). The scene is drawn once without any light. For each pixel three textures keep what a lamp
   has to know about the surface: its place, its normal and its colour. The depth is kept as well. Keys `2` to `5`
   show them.
2. **Light** (`nearby.frag`). For each lamp a box around its reach is drawn. The fragment shader runs only for the
   pixels inside this box, reads the three textures and adds the light of this one lamp.

So the work depends on how many pixels a lamp reaches, and no longer on how many surfaces lie behind each other.

Two details:

- The light of a real lamp falls with the square of the distance but never reaches zero. Here it is multiplied by a
  curve that ends at zero exactly at the border of the box, so the box is not visible.
- The **far** sides of the boxes are drawn, without a depth test. The near sides would be missing if the camera is
  inside the box.

`F` draws the same picture in the simple way, and `F3` shows the time of the graphics card for both.

## Worth trying

Press `F3` and change between the two ways with `F`. Walk close to a lamp and look at `3`, the stored normals.

## Start

In the main folder:

```
./build deferred_shading
deferred_shading/build/deferred_shading
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
deferred_shading/build/deferred_shading --render doc/deferred_shading.png --size 480x270
```

## Keys

```
Shown
  1         result (at the start)
  2         stored positions
  3         stored normals
  4         stored colours
  5         stored depth
Comparison
  F         two steps: store, then light / one step: all lamps for every surface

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

Only one sample per pixel is stored, so edges are not smoothed and `--samples` has no effect. Transparent things
cannot be stored this way. The lamps throw no shadows and shine through the columns. Which of the two ways is faster
depends on the graphics card and on the view.

## Literature

- [M. Deering, S. Winner, B. Schediwy, C. Duffy, N. Hunt: The triangle processor and normal vector shader, 1988](https://doi.org/10.1145/378456.378468): light after storing
- [T. Saito, T. Takahashi: Comprehensible rendering of 3-D shapes, 1990](https://doi.org/10.1145/97880.97901): pictures of places and normals
