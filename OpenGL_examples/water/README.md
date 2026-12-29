# water

A pool whose floor goes down in four steps. Posts with red rings are mirrored in the water, coloured balls lie on the
floor. There are four kinds of waves and four lights.

![water](../doc/water.png)

## How it works

What the eye sees at a point of the surface comes from two directions: a part of the light is mirrored, the rest comes
from below. The example makes one picture of each and mixes them.

1. **The mirrored picture.** A flat mirror shows what an eye at the mirrored place would see. So the scene is drawn
   once more with the camera reflected at the surface, and only the part above the water.
2. **The picture behind the surface.** The scene from the real place, only the part below the water.
3. **The surface** (`surface.frag`) looks up both pictures at its own place on the screen. The waves shift the lookup
   a little.

**How much is mirrored** follows from Fresnel's equations: 2 percent when looking straight down, almost everything at
a flat angle. From below there is an angle at which all light is mirrored, and the water becomes a perfect mirror.

**Depth.** Water swallows red light first (`murk.glsl`). The longer the way through the water, the bluer and darker
the floor gets, until only the colour of the water is left.

**Bright lines on the floor.** A wave crest works like a lens and collects light, a trough scatters it.
`poolside.frag` finds the point of the surface through which the light came, and measures how strongly the water is
curved there.

If the camera goes below the surface, both halves change their roles; the rest stays the same.

## Worth trying

Fly over the pool and look straight down with `K`, then sink until you look flat over the water. Dive with `Page Down`
and look up with `I`. `O` switches the light off.

## Start

In the main folder:

```
./build water
water/build/water
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
water/build/water --render doc/water.png --size 480x270
```

## Keys

```
Waves
  E         long waves (at the start)
  R         crossing waves
  T         rings from drops
  Y         ripples
Light
  V         high sun (at the start)
  B         circling sun
  N         evening sun
  M         cool light from behind
Comparison
  O         light on / light off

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

Mirrored and refracted rays are replaced by shifts of flat pictures. That is good for small waves; steep ones would
need real rays. Things under water appear at their true place and not lifted, as they would by refraction. Things in
the water make no waves.

## Literature

- [P. J. Diefenbach, N. I. Badler: Multi-pass pipeline rendering, 1997](https://doi.org/10.1145/253284.253308): mirrors and glass with several pictures
- [A. Fournier, W. T. Reeves: A simple model of ocean waves, 1986](https://doi.org/10.1145/15886.15894): sums of waves, and long waves being faster
