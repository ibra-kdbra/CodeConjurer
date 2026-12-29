# texture_filtering

A checkerboard that reaches to the horizon. In the distance hundreds of fields fall into a single pixel, and the
filter decides what becomes of them.

![texture_filtering](../doc/texture_filtering.png)

## How it works

For each pixel the card has to choose a colour from the texture. Near the camera one field covers many pixels, and
every method works. Far away one pixel covers many fields:

| Key | Rule | In the distance |
|---|---|---|
| `X` | the one texture pixel that is hit | noise that flickers when the board turns |
| `C` | mean of the four nearest | almost the same: four are too few |
| `V` | one value from a smaller copy (mipmap) that has the right size | calm and grey, with visible steps between the copies |
| `B` | mean of four in two copies, blended | calm and grey, without steps |

**Mipmaps** are copies of a half, a quarter, an eighth of the size. In each the pixels are the means of the copy
before, so the last one is a single grey pixel. The card chooses the copy in which a pixel of the texture is about as
large as a pixel of the window.

**Anisotropy.** At a flat angle a window pixel covers a long and narrow piece of the board. A square of the right
length is much too wide, and the board becomes grey too early. With an anisotropy of 8 the card may take up to eight
smaller squares along the piece. The fields stay visible much further out.

The filter is not a part of the texture but of a **sampler object**. The example has one texture and four samplers.

## Worth trying

Compare `X` and `B` while the board turns, then press `B` and go through `1` to `4`.

## Start

In the main folder:

```
./build texture_filtering
texture_filtering/build/texture_filtering
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
texture_filtering/build/texture_filtering --render doc/texture_filtering.png --size 480x270
```

## Keys

```
Filter
  X         nearest
  C         linear
  V         nearest mipmap
  B         between mipmaps (at the start)
Anisotropy
  1         anisotropy 1 (at the start)
  2         anisotropy 2
  3         anisotropy 4
  4         anisotropy 8
Board
  M         turning (at the start)
  N         still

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

If the card offers less anisotropy than a key asks for, the lower line says so and the largest offered value is used.
What anisotropy does together with `X` and `C` is left to the driver.

## Literature

- [L. Williams: Pyramidal parametrics, 1983](https://doi.org/10.1145/964967.801126): mipmaps
- [EXT_texture_filter_anisotropic](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_filter_anisotropic.txt)
