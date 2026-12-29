# rotating_cube

A cube with six colours turns above a dark square, once in twelve seconds.

![rotating_cube](../doc/rotating_cube.png)

## How it works

**Movement is a matrix.** The corners of the cube never change in memory. For each picture `rotating_cube.cpp` makes
one matrix out of four steps, read from right to left: turn the cube around its own axis, lift it to its place, turn
the world so that the camera looks along an axis, and make far things small. `solid.vert` multiplies each corner by
the product. The square on the ground uses the same shader with a matrix without the first two steps.

**What is in front is decided for each pixel.** Beside the colour the card stores the depth of what it has drawn. A
new pixel is written only if it is nearer than the stored one. So the sides of the cube can be drawn in any order, and
the square may be drawn before the cube.

**Six colours need 24 corners.** Three sides meet in each corner of a cube, and each of them wants its own colour
there. Therefore the box has four corners of its own for every side.

## Worth trying

Go below the ground with the mouse. The square now hides the cube, although the cube is drawn later.

## Start

In the main folder:

```
./build rotating_cube
rotating_cube/build/rotating_cube
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
rotating_cube/build/rotating_cube --render doc/rotating_cube.png --size 480x270
```

## Keys

```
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

There is no light in the scene; each side has one constant colour. `sphere_light` continues there.

## Literature

- [GLM, the library for vectors and matrices used here](https://glm.g-truc.net/)
- E. Catmull: A Subdivision Algorithm for Computer Display of Curved Surfaces, thesis, University of Utah, 1974: introduces the depth buffer
