# atmospheric_scattering

A planet with seas and islands. Its air shines blue on the lit side and orange where day and night meet. The sun goes
around it in 40 seconds.

![atmospheric_scattering](../doc/atmospheric_scattering.png)

## How it works

Air is not visible by itself, but it turns light aside. The example follows the light on its way (`air.glsl`):

- For each pixel a ray goes from the eye into the scene. The part of it that lies inside the air is divided into 24
  steps.
- At each step the question is how much sunlight arrives there. A second walk with 8 steps towards the sun adds up the
  air in between. If the planet is in the way, nothing arrives.
- A small part of the light that arrives turns towards the eye. On the way to the eye the air takes away a part of it
  again.

The colours follow from two kinds of particles:

| | Turns aside | Direction |
|---|---|---|
| Molecules | blue five times as often as red | forward and back alike |
| Dust | all colours alike | mostly forward |

By day the blue light comes from everywhere, and the sky is blue. At the border of the night the sunlight has a long
way through the air. The blue part is lost on the way, and what is left is orange. If the sun stands behind the edge
of the planet, the dust sends its light forward to the eye as a narrow bright line.

The density of the air falls quickly with the height. The planet has a radius of 10 units, the air ends 0.7 units
above the ground.

## Worth trying

Fly around the planet to the night side until the sun is just behind the edge. Fly down into the air and look at the
horizon.

## Start

In the main folder:

```
./build atmospheric_scattering
atmospheric_scattering/build/atmospheric_scattering
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
atmospheric_scattering/build/atmospheric_scattering --render doc/atmospheric_scattering.png --size 480x270
```

## Keys

```
Sun
  N         sun moves (at the start)
  M         sun stands still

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

Light is turned aside only once (single scattering). Real twilight is brighter, because light is scattered many times.
The air is thicker in relation to the planet than that of the earth, so that it can be seen. The shader does a lot of
work for each pixel; a slow graphics card may need a smaller window.

## Literature

- [T. Nishita, T. Sirai, K. Tadamura, E. Nakamae: Display of the earth taking into account atmospheric scattering, 1993](https://doi.org/10.1145/166117.166140): the method
- [W. M. Cornette, J. G. Shanks: Physically reasonable analytic expression for the single-scattering phase function, 1992](https://doi.org/10.1364/AO.31.003152): the formula for dust
- [E. Bruneton, F. Neyret: Precomputed Atmospheric Scattering, 2008](https://doi.org/10.1111/j.1467-8659.2008.01245.x): how to include light that is scattered several times
