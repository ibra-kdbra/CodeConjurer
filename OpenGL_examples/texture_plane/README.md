# texture_plane

A square turns slowly and carries a picture with arrows to TOP and LEFT and a large F. The second key shows a
checkerboard instead.

![texture_plane](../doc/texture_plane.png)

## How it works

A **texture** is a picture in the memory of the graphics card. Every corner of the square has, besides its place, a
pair of texture coordinates: (0, 0) is the lower left corner of the picture, (1, 1) the upper right one. Between the
corners the coordinates are blended like the colours in `triangle`, and the fragment shader looks up the picture
there.

**Which row comes first?** Picture files begin with the top row, OpenGL expects the lowest row first. A picture that
is handed over as it was read stands on its head. `texture_plane.cpp` turns the order of the rows around before the
upload. The built-in picture is made for finding such mistakes: every wrong turn and every mirroring can be read from
it.

**Smaller copies.** When the square is far away, many pixels of the texture fall into one pixel of the window. For
this case the card keeps copies of a half, a quarter, an eighth of the size and so on. `texture_filtering` shows what
happens without them.

**The checkerboard has four pixels.** Its coordinates run from 0 to 5, and beyond 1 the texture begins again.

## Worth trying

Look at the square from below: now everything is mirrored, as on a window pane that is read from the wrong side.

## Start

In the main folder:

```
./build texture_plane
texture_plane/build/texture_plane
texture_plane/build/texture_plane --image doc/water.png
```

Its own option:

- `--image FILE` shows a picture of your own, a PNG or PPM file of any size up to the limit of the graphics card. The
  square takes the proportions of the picture. Transparent parts show the background.

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
texture_plane/build/texture_plane --render doc/texture_plane.png --size 480x270
```

## Keys

```
On the square
  1         picture (at the start)
  2         checkerboard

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

A file that is damaged or too large ends the program with a message and status 1. Other formats than PNG and PPM (P6)
are not read.

## Literature

- [P. Heckbert: Survey of Texture Mapping, 1986](https://doi.org/10.1109/MCG.1986.276672)
- [Portable Network Graphics (PNG) Specification](https://www.w3.org/TR/png-3/)
