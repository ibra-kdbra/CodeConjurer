# sky

A ring of stones on a plain, and a day that lasts one minute: blue noon, red sunset, night with stars.

![sky](../doc/sky.png)

## How it works

One number decides everything: **the height of the sun**. `colours.glsl` makes three shares out of it, for day, dusk
and night. They always add up to one and change without a jump.

Each of the three moods is a small recipe for the colour of the sky in a direction:

- **Day**: deep blue above, pale blue at the horizon.
- **Dusk**: dark blue above; at the side of the sun layers of orange and red, which fade towards the other side.
- **Night**: almost black. Stars appear: space is divided into small cells, and about one cell in twenty has a star at
  a random place.

The light on the land uses the same functions as the sky. The sun is white from above, red near the horizon and gone
below it. The shadow side of the stones gets the colour of the sky above. So land and sky always fit together.

`sky.frag` draws no dome and no box. It runs for every pixel of the window and calculates the direction in which the
pixel looks from the inverse matrix of the camera.

## Worth trying

Press `Y` and then `V`, `B`, `N`, `M`, or `T` to let the day run.

## Start

In the main folder:

```
./build sky
sky/build/sky
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
sky/build/sky --render doc/sky.png --size 480x270
```

## Keys

```
Sun
  T         sun moves (at the start)
  Y         sun stands still
Place of the sun
  V         noon
  B         afternoon
  N         sunset
  M         night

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

The colours are chosen by eye and not calculated from the physics of air; that is the subject of
`atmospheric_scattering`. There are no clouds, no moon, and the stones throw no shadows.

## Literature

- [A. J. Preetham, P. Shirley, B. Smits: A practical analytic model for daylight, 1999](https://doi.org/10.1145/311535.311545): a formula for the same purpose that follows measurements
