# framebuffer

Coloured cubes turn above a chequered floor. Six effects change the finished picture: inverted colours, three blurs,
edges and broken glass.

![framebuffer](../doc/framebuffer.png)

## How it works

Normally OpenGL draws into the window. A **framebuffer object** sends the picture somewhere else, here into a texture.
After that the scene is only a picture, and a second shader can read it at any place.

1. The scene is drawn into a memory with several samples for each pixel, for smooth edges.
2. `glBlitFramebuffer` writes the mean of the samples into a texture. The effects work on this smooth picture.
3. One triangle that covers the whole window is drawn. Its fragment shader reads the texture and makes the effect.

| Key | Shader | What it does |
|---|---|---|
| `1` | `colours.frag` | one minus the colour |
| `2` `3` `4` | `blur.frag` | mean of the surroundings with weights from a bell curve |
| `5` | `edges.frag` | measures how much the brightness changes across and upwards |
| `6` | `glass.frag` | divides the picture into splinters; each one shows it from a slightly different place |

**The blur runs in two passes.** A square of 60 x 60 pixels has 3600 values. A bell curve in two dimensions is the
product of two curves in one dimension, so the picture can be blurred along the rows first and along the columns
afterwards. That needs 120 values and gives the same result.

**At the border** the texture repeats its last pixel (`GL_CLAMP_TO_EDGE`). Otherwise the opposite side of the picture
would be mixed in.

## Worth trying

Compare `2` and `4`, then make the window larger. The blur is measured in parts of the height of the picture, so it
looks the same at every size.

## Start

In the main folder:

```
./build framebuffer
framebuffer/build/framebuffer
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
framebuffer/build/framebuffer --render doc/framebuffer.png --size 480x270
```

## Keys

```
Effect
  0         none (at the start)
  1         inverted
  2         small blur
  3         medium blur
  4         large blur
  5         edges
  6         broken glass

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

The effects work on the stored colours, not on amounts of light. A blur of light would make bright spots larger;
`magic_effects` does it that way.

## Literature

- [ARB_framebuffer_object](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_framebuffer_object.txt): the text of the extension with many examples
- [S. Worley: A cellular texture basis function, 1996](https://doi.org/10.1145/237170.237267): the splinters
