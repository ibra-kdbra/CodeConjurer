# tessellation_shader

A surface that moves in waves. It is made from only 18 triangles; the graphics card divides them into smaller ones.
`M` shows the wire frame.

![tessellation_shader](../doc/tessellation_shader.png)

## How it works

Two shaders come between the vertex shader and the pixels:

1. The **control shader** (`patch.tesc`) runs for each of the 18 triangles, called patches here. It says into how many
   parts each edge is to be divided, and how fine the inside is.
2. The card makes the new triangles.
3. The **evaluation shader** (`patch.tese`) runs once for each new corner. It gets the place of the corner inside the
   patch and calculates where it belongs: `y` is the sum of two sine waves, one along each axis.

**The normal** can be calculated exactly, because the slope of a sine is a cosine. The light therefore fits the
surface even where the triangles are large.

**The level follows the distance.** A near patch is divided into up to 40 parts, a far one into 2. Two patches share
each edge, and if they divided it differently there would be a gap. So the level of an edge depends only on the edge
itself, on the distance of its middle from the eye. The two patches do not need to know about each other and find the
same number.

## Worth trying

Press `M` and then `1` to `9`: level 1 shows the 18 triangles, and with every level the wave becomes rounder. `0` goes
back to the level by distance; fly closer and watch the triangles.

## Start

In the main folder:

```
./build tessellation_shader
tessellation_shader/build/tessellation_shader
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
tessellation_shader/build/tessellation_shader --render doc/tessellation_shader.png --size 480x270
```

## Keys

```
Triangles
  M         wire frame
  N         surface (at the start)
Division
  0         level by distance (at the start)
  1         level 1
  2         level 2
  3         level 3
  4         level 4
  5         level 5
  6         level 6
  7         level 7
  8         level 8
  9         level 9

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

Needs OpenGL 4.0; with less the program ends with a message and status 1. The levels are whole numbers, so new corners
appear at once when the camera moves. With small triangles near the eye this is hard to see.

## Literature

- [ARB_tessellation_shader](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_tessellation_shader.txt)
- [H. Moreton: Watertight tessellation using forward differencing, 2001](https://doi.org/10.1145/383507.383520): about surfaces without gaps
