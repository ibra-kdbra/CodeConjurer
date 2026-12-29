# triangle

One triangle on a dark background. Its corners are pure red, green and blue; everything between them is a blend.

![triangle](../doc/triangle.png)

## How it works

This is the shortest way from numbers in memory to a picture, and every other example contains it.

1. `triangle.cpp` puts fifteen numbers into a **buffer** in the memory of the graphics card: two coordinates and three
   colour values for each corner.
2. A **vertex array** notes how these numbers are to be read: input 0 of the shader takes two of them, input 1 the
   next three, and the next corner begins five numbers further on.
3. The **vertex shader** (`triangle.vert`) runs three times, once for each corner. It says where the corner appears in
   the picture and passes the colour on.
4. The card finds the pixels inside the triangle. For each of them it mixes the outputs of the three corners. The
   weights are the shares of the three small triangles that the pixel forms with the sides, so they always add up to
   one.
5. The **fragment shader** (`triangle.frag`) runs once for each pixel and writes the mixed colour.

In the middle all three weights are one third, and so are red, green and blue there. This is also what the test
checks.

## Worth trying

Turn the triangle until you see it from the side: it has no thickness and disappears. Seen from behind, red is still
at the top, but green and blue have changed places.

## Start

In the main folder:

```
./build triangle
triangle/build/triangle
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
triangle/build/triangle --render doc/triangle.png --size 480x270
```

## Keys

```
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

The colours are blended as they are stored in the picture, not as amounts of light. A blend of light would look
brighter between the corners. The examples with lamps take care of this difference.

## Literature

- [The OpenGL Graphics System, version 3.3, core profile](https://registry.khronos.org/OpenGL/specs/gl/glspec33.core.pdf): chapter 2 describes the way from the buffer to the shader, chapter 3 the blending between the corners
- [The OpenGL Shading Language 3.30](https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.3.30.pdf)
