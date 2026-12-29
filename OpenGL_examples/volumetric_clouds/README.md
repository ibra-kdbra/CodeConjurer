# volumetric_clouds

Clouds move over a town of towers and throw shadows on it. The amount goes from none to a closed cover, at noon or in
the evening.

![volumetric_clouds](../doc/volumetric_clouds.png)

## How it works

A cloud has no surface. It is a space in which the density of the drops changes from place to place. `density.glsl`
says how dense it is at a point:

1. A cube of 64 x 64 x 64 random values, made at the start, has several layers of smooth noise. Its opposite sides fit
   together, so it can be repeated. Two lookups at different sizes are added: large shapes and small ones.
2. Only what lies above a limit is a cloud. `N` and `M` move this limit.
3. A profile makes the clouds flat at the bottom and round at the top.

`clouds.frag` walks along each view ray through the layer in 44 steps. At each step the cloud adds light and covers a
part of what is behind. The light has two sources:

- **The sun.** Five more steps towards the sun find out how much cloud is in between. So clouds are dark at the bottom
  and bright at the edges.
- **The sky**, stronger near the top.

The first steps are the nearest ones, so the order is right from every direction, also from above. The ray ends at the
first tower, whose depth was drawn before.

The same function gives the **shadows** on the ground. In the evening the sun is orange and the shadows are dark blue,
because only the sky lights them.

## Worth trying

Hold `M` until the sky is closed and watch the town. Press `C` for the evening. Fly up through the layer with `Page
Up` and look down.

## Start

In the main folder:

```
./build volumetric_clouds
volumetric_clouds/build/volumetric_clouds
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
volumetric_clouds/build/volumetric_clouds --render doc/volumetric_clouds.png --size 480x270
```

## Keys

```
Clouds
  N         fewer clouds
  M         more clouds
Hour
  X         noon (at the start)
  C         evening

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

This is the example with the most work for each pixel: up to 44 steps with 6 densities of two lookups each. A slow
card needs a smaller window. Fine grain at the edges comes from the limited number of steps. Seen from high above the
shapes repeat. Light that is scattered several times inside the cloud is replaced by the light of the sky.

## Literature

- [J. T. Kajiya, B. P. Von Herzen: Ray tracing volume densities, 1984](https://doi.org/10.1145/964965.808594): light on its way through a cloud
- [K. Perlin, E. M. Hoffert: Hypertexture, 1989](https://doi.org/10.1145/74334.74359): solid shapes from noise
