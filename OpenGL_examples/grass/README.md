# grass

A meadow with 90000 blades. Gusts of wind run over it.

![grass](../doc/grass.png)

## How it works

No blade is stored anywhere. `blade.glsl` is a function: the number of a blade and the number of one of its seven
corners go in, the place, the normal and the colour come out. The place of the root, the size, the direction and the
shade are random values that depend only on the number of the blade. That is why a blade is the same in every picture.

The function can be called in two ways, and that is what the example compares:

- **Copies in one call** (`1`): `glDrawArraysInstanced` draws a strip of seven corners 90000 times. The vertex shader
  `copies.vert` gets the number of the copy.
- **Geometry shader** (`2`): one point is drawn for each blade, and `grow.geom` turns the point into a strip.

`F3` shows the time the card needs for each of the two.

**Wind.** A smooth random pattern moves over the meadow and says how strong the wind is at a place. The movement of a
corner grows with the square of its height on the blade: the root stands still, the tip moves most. A blade that bends
does not get longer, so its tip sinks.

**Distance.** Far away a blade is much narrower than a pixel. Such a blade would appear and disappear from picture to
picture. Therefore it never gets narrower than about 0.7 pixels.

## Worth trying

Change between `1` and `2`: the picture stays the same. Start with `--blades 5000` to see single blades.

## Start

In the main folder:

```
./build grass
grass/build/grass
grass/build/grass --blades 5000
```

Its own option:

- `--blades N`: number of blades, 1 to 1000000.

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
grass/build/grass --render doc/grass.png --size 480x270
```

## Keys

```
Blades come from
  1         copies in one call (at the start)
  2         geometry shader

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

All blades are drawn, also those behind the camera. They throw no shadows, only their lower part is darker. Which of
the two ways is faster depends on the graphics card.

## Literature

- [W. T. Reeves, R. Blau: Approximate and probabilistic algorithms for shading and rendering structured particle systems, 1985](https://doi.org/10.1145/325165.325250): grass from random numbers
- [ARB_geometry_shader4](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_geometry_shader4.txt)
