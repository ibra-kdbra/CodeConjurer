# magic_effects

Five spells on a round stone, one at a time: a fire, a cluster of ice crystals, lightning, a circle with turning
signs, and a green aura around a figure.

![magic_effects](../doc/magic_effects.png)

## How it works

Each spell uses another way to make something that has no solid surface.

- **Fire** (`flame.vert`): 2600 particles whose place follows from their number and their age. They rise, turn slowly
  and come together at the top.
- **Ice** (`crystal.vert`): 46 copies of one prism with a tip. The golden angle spreads them over the stone without a
  pattern. They shoot up one after the other, the middle ones first. Small faces inside them flash up in turn.
- **Lightning** (`lightning.h`): a straight line from the sky to the stone is broken in the middle, and the middle
  moves to a random side by a part of the length. Both halves are treated in the same way, six times. Sometimes a
  branch leaves at the break. Strikes follow a timetable that depends only on the time: one in each second, never
  quite regular.
- **Circle** (`circle.frag`): one square. For each pixel the shader calculates the distance to rings, stars and signs;
  where it is small, there is a line. A sign joins random points of a grid of 3 x 3.
- **Aura** (`veil.frag`, `mote.vert`): a cylinder with rising noise, and small lights that climb in a spiral.

Things that shine are *added* to the picture and need no order.

**The glow.** A screen cannot show a lamp that is brighter than white, but the eye knows how a bright lamp looks: its
light spills over its surroundings. The scene is drawn with numbers that may be larger than one. `bright.frag` keeps
only the bright parts, at half the size; `spread.frag` blurs them twice, narrow and wide; `together.frag` adds them
again.

## Worth trying

Press `R` in every spell to see its beginning. Go closer to the fire: the particles grow as real things do.

## Start

In the main folder:

```
./build magic_effects
magic_effects/build/magic_effects
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
magic_effects/build/magic_effects --render doc/magic_effects.png --size 480x270
```

## Keys

```
Spell
  1         fire (at the start)
  2         ice crystals
  3         lightning
  4         magic circle
  5         healing aura
Again
  R         start from the beginning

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

The glow is a blur of what is in the picture; a lamp outside the window does not glow into it. The spells light the
stones as one lamp without shadows. Many overlapping particles near the camera cost time.

## Literature

- [T. Reed, B. Wyvill: Visual simulation of lightning, 1994](https://doi.org/10.1145/192161.192256)
- [A. Fournier, D. Fussell, L. Carpenter: Computer rendering of stochastic models, 1982](https://doi.org/10.1145/358523.358553): breaking lines in the middle
- [G. Spencer, P. Shirley, K. Zimmerman, D. P. Greenberg: Physically-based glare effects for digital images, 1995](https://doi.org/10.1145/218380.218466): why bright things glow
