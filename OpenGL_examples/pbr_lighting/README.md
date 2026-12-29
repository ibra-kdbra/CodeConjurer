# pbr_lighting

49 balls of one material. From left to right they turn from an ordinary body into metal, from bottom to top from
polished to rough. Four lamps circle in front of them.

![pbr_lighting](../doc/pbr_lighting.png)

## How it works

Two numbers and a colour describe the material, and `material.glsl` makes the light from them.

**Metal or not.** Light that meets a body is mirrored at the surface, or it enters, is coloured inside and comes out
in all directions. Plastic, wood and stone mirror only about 4 percent, without a colour. Metal swallows all light
that enters; it mirrors 60 percent and more, and its colour is the colour of the mirrored light.

**Rough or smooth.** The surface is thought of as many tiny mirrors. What reaches the eye is the product of three
answers:

1. *How many of them are turned the right way*, halfway between lamp and eye? On a smooth surface almost all stand
   level: a small bright highlight. On a rough one they point everywhere: a wide and weak one.
2. *How many of these are hidden* by their neighbours, from the lamp or from the eye?
3. *How much does each one mirror?* At a flat angle every material becomes a mirror.

**No light from nothing.** What is mirrored cannot enter the body as well. Therefore the part that enters is reduced
by the mirrored part, on the way in and on the way out. A white ball never sends out more than it gets; a test adds up
the light over all directions.

Metal needs something to mirror. `ball.frag` has an invisible studio with a wide lamp above, a blue one at the side
and grey walls, calculated and not a picture.

## Worth trying

Compare the lowest row of `1` and `4`: gold colours its highlights, red plastic has white ones.

## Start

In the main folder:

```
./build pbr_lighting
pbr_lighting/build/pbr_lighting
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
pbr_lighting/build/pbr_lighting --render doc/pbr_lighting.png --size 480x270
```

## Keys

```
Material
  1         gold (at the start)
  2         silver
  3         copper
  4         red plastic
  5         rubber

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

The mirrored studio gets softer with the roughness by a simple rule and not by a sum over all directions. Light that
is mirrored twice between the tiny mirrors is missing, so rough metal is a little too dark. The balls throw no shadows
and do not mirror each other.

## Literature

- [R. L. Cook, K. E. Torrance: A Reflectance Model for Computer Graphics, 1982](https://doi.org/10.1145/357290.357293): the three factors
- [T. S. Trowbridge, K. P. Reitz: Average irregularity representation of a rough surface for ray reflection, 1975](https://doi.org/10.1364/JOSA.65.000531): factor 1
- [B. Smith: Geometrical shadowing of a random rough surface, 1967](https://doi.org/10.1109/TAP.1967.1138991): factor 2
- [E. Heitz: Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs, 2014](https://jcgt.org/published/0003/02/03/): factor 2, with a clear introduction
- [C. Schlick: An Inexpensive BRDF Model for Physically-based Rendering, 1994](https://doi.org/10.1111/1467-8659.1330233): factor 3
