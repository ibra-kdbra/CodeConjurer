# bumpmapping

A square that seems to be made of rough rock, or of round stones, while a lamp moves close above it. In truth it
consists of two triangles.

![bumpmapping](../doc/bumpmapping.png)

## How it works

The eye judges the shape of a surface by its light. So it is enough to change the **normal** with which the light is
calculated; the surface can stay flat.

`relief.glsl` gives a height for each place of the square. There are two reliefs, both calculated in the shader:

- **gradient noise**: each corner of a grid gets a random slope, and the slopes are blended;
- **cell noise**: each cell of a grid gets a point at a random place. The distance to the nearest point gives round
  stones.

For each pixel `rough.frag` asks for the height a little to the left and to the right, in front and behind. The two
differences say how steep the relief is, and a surface that rises to the right has a normal that leans to the left:
`normal = normalize(-riseX, 2 * way, -riseZ)`.

A pixel that is far away covers a larger piece of the square. There the four places are further apart, so that details
smaller than a pixel do not flicker.

## Worth trying

`F` shows the same square without the bumps, `H` the heights as grey values. Go down until you look at the square from
the side: the edge is a straight line. That is the price of the trick.

## Start

In the main folder:

```
./build bumpmapping
bumpmapping/build/bumpmapping
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
bumpmapping/build/bumpmapping --render doc/bumpmapping.png --size 480x270
```

## Keys

```
Relief
  1         gradient noise (at the start)
  2         cell noise
Lamp
  V         lamp moves (at the start)
  B         lamp stands still
Comparison
  F         with bumps / without bumps
Height
  H         with light / height as grey value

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

The bumps throw no shadows, do not hide each other and do not change the outline. In `tessellation_shader` the surface
really moves.

## Literature

- [J. F. Blinn: Simulation of wrinkled surfaces, 1978](https://doi.org/10.1145/965139.507101): the idea
- [K. Perlin: Improving noise, 2002](https://doi.org/10.1145/566654.566636): the curve used for blending
- [S. Worley: A cellular texture basis function, 1996](https://doi.org/10.1145/237170.237267): cell noise
