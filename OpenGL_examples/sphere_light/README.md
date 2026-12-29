# sphere_light

A lamp, drawn as a small bright ball, moves around a sphere above a plane. Three keys choose how often the light is
calculated: once per triangle, once per corner, or once per pixel.

![sphere_light](../doc/sphere_light.png)

## How it works

The formula for the light stands in `lamp.glsl` and is the same in all three cases. It has two parts:

- **Matt**: a surface that is turned towards the lamp gets more light than one that is lit from the side. The amount
  follows the cosine of the angle between the normal and the direction to the lamp.
- **Highlight**: a surface that is a little shiny mirrors the lamp. The highlight is brightest where the normal points
  exactly between the lamp and the eye, and a high power of the cosine makes it small.

Only the place where the formula runs is different:

| Key | Runs | Effect |
|---|---|---|
| `0` | for one corner of each triangle; the result counts for the whole triangle (`flat`) | the triangles become visible |
| `1` | for each corner; the results are blended | smooth, but a highlight between the corners is lost or shows the triangles |
| `2` | for each pixel, with a blended normal | a round highlight |

For the first case the sphere has its own mesh in which every triangle has one normal, at a right angle to its
surface.

The **spot light** compares the direction from the lamp to the surface with the direction in which the lamp points.
Inside 19 degrees everything arrives, outside 27 degrees nothing, with a soft passage between.

## Worth trying

Press `1` and watch the highlight while the lamp circles: it seems to jump from corner to corner. `2` cures it with
the same sphere and the same formula.

## Start

In the main folder:

```
./build sphere_light
sphere_light/build/sphere_light
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
sphere_light/build/sphere_light --render doc/sphere_light.png --size 480x270
```

## Keys

```
Light is calculated
  0         once per facet
  1         at the corners
  2         at every pixel (at the start)
Highlight
  S         highlight (at the start)
  A         no highlight
Lamp
  W         spot light
  Q         light in all directions (at the start)
Movement
  Y         lamp goes up and down
  X         lamp circles (at the start)

Camera
  I K J L               turn around the scene
  Up Down Left Right    turn around the scene
  Home                  start view
  left button           drag to turn the view
  wheel                 nearer, farther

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

There are no shadows. The light goes through the sphere, so the plane is bright below it as well; `shadow_mapping`
shows what is missing.

## Literature

- [H. Gouraud: Continuous Shading of Curved Surfaces, 1971](https://doi.org/10.1109/T-C.1971.223313): key `1`
- [B. T. Phong: Illumination for computer generated pictures, 1975](https://doi.org/10.1145/360825.360839): key `2`
- [J. F. Blinn: Models of light reflection for computer synthesized pictures, 1977](https://doi.org/10.1145/563858.563893): the direction between lamp and eye
