# ambient_occlusion

Green blocks of different height stand close together. The gaps between them and the ground at their feet are darker
than the open surfaces.

![ambient_occlusion](../doc/ambient_occlusion.png)

## How it works

On a cloudy day light comes from the whole sky. A place in a corner sees only a part of the sky and gets less light.
To calculate this exactly one would have to look from every place in all directions. The example estimates it from
what the picture knows already:

1. **Store.** The scene is drawn once; for each pixel the depth and the normal of the surface are kept
   (`surface.frag`).
2. **Estimate.** For each pixel `estimate.frag` chooses 24 places in the space around it, not more than 1.1 units
   away, and looks up the depth of the picture in their direction. If the visible surface lies in front of such a
   place, the place is covered. The share of the covered places is the darkening. A surface that is much nearer to the
   eye belongs to another object and does not count. Without this rule things in front of a distant ground would get a
   dark border.
3. **Smooth.** Each pixel in a square of 4 x 4 uses other directions. That gives a grain, and `smooth.frag` takes the
   mean of exactly 4 x 4 pixels, leaving out those that belong to another surface.
4. **Light.** The light of the sky is multiplied by the result. The light of the sun is not, because it comes from one
   direction.

The keys choose where the 24 places lie. With fixed directions (`R`) the error is the same in each pixel and shows as
stripes. In `R`, `T` and `Y` half of the places lie behind the surface, so even an open plane becomes grey. In `U`
they are turned to the side of the normal, and an open plane stays bright.

## Worth trying

Press `O` to see the darkening alone and go through `R`, `T`, `Y` and `U`.

## Start

In the main folder:

```
./build ambient_occlusion
ambient_occlusion/build/ambient_occlusion
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
ambient_occlusion/build/ambient_occlusion --render doc/ambient_occlusion.png --size 480x270
```

## Keys

```
Darkening
  E         off
  R         fixed directions
  T         random directions
  Y         random, more samples near the point
  U         random, half sphere above the surface (at the start)
Shown
  O         whole picture / only the darkening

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

Only what is in the picture can cover something. Near the border of the picture, and beside things that are hidden
behind others, the darkening is too weak. The estimate is made with one sample per pixel, so edges of blocks can show
a thin bright or dark line.

## Literature

- [M. Mittring: Finding next gen, 2007](https://doi.org/10.1145/1281500.1281671): the estimate from the depths of the picture
- [P. Shanmugam, O. Arikan: Hardware accelerated ambient occlusion techniques on GPUs, 2007](https://doi.org/10.1145/1230100.1230113)
