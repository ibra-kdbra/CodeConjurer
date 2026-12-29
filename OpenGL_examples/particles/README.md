# particles

A camp fire at night in a clearing, while snow is falling.

![particles](../doc/particles.png)

## How it works

A **particle** is a small square that always faces the camera. The usual way is to keep a list of all of them and to
move each one a little in every step. Here there is no list: **the place of a particle is a function of its number and
the time** (`snow.vert`, `fire.vert`). The number gives, through a random function, its speed, its size and the moment
of its birth. The time says how old it is and how many lives it has had. Each life gets another random place at the
start.

That has three advantages: nothing has to be sent to the card, the scene can start at any moment, and it looks the
same with 30 and with 144 pictures per second.

**Snow** falls from a height of nine units, moves a little to and fro, lies on the ground for a moment and disappears.
All movement depends on the height that it has fallen, so it stops when the flake arrives.

**Fire** starts wide and white-yellow. Hot air pulls it together, so it gets narrower towards the top, and it becomes
orange and then dark red.

**In which order?** Transparent things normally have to be drawn from back to front. Both kinds avoid it:

- Flames only *add* light (`glBlendFunc(GL_ONE, GL_ONE)`). A sum does not depend on the order.
- Flakes are solid. The depth buffer sorts them. Their soft edge comes from the samples of each pixel: a half
  transparent pixel covers half of the samples.

## Worth trying

Start with `--particles 200` and follow a single flake down to the ground.

## Start

In the main folder:

```
./build particles
particles/build/particles
particles/build/particles --particles 100000
```

Its own option:

- `--particles N`: number of particles, 0 to 100000 (12000 without the option); a fifth of them belong to the fire.

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
particles/build/particles --render doc/particles.png --size 480x270
```

## Keys

```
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

Flakes do not see the trees and fall through them. With `--samples 0` the flakes have hard edges. The fire is a lamp
for the ground and the snow, but throws no shadows.

## Literature

- [W. T. Reeves: Particle Systems - a Technique for Modeling a Class of Fuzzy Objects, 1983](https://doi.org/10.1145/357318.357320)
