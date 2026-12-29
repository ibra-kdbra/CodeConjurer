# mouse_control

A cube with a different thing on each of its sides: a ball in front, a small box on the right, a prism on the left and
a cone on top. Hold the left button and move the mouse to go around it; the wheel changes the distance.

![mouse_control](../doc/mouse_control.png)

## How it works

The camera sits on an invisible sphere around the middle of the scene. Three numbers describe its place completely: an
angle around the vertical axis, a height angle, and a distance. `turntable.h` holds them.

- **A movement of the mouse is added to the two angles.** The amount is measured in heights of the window: one height
  is half a turn. So the same movement of the hand has the same effect in a small and in a large window, and it does
  not matter how many events the system makes out of it.
- **The place follows from the angles**, by sine and cosine. The angles are the truth and the place is calculated from
  them. The other way round small errors would add up, and the distance would change while turning.
- **The height angle ends at 89 degrees.** At 90 degrees the direction of view and "up" would be the same line; then
  the matrix of the camera is not defined, and the picture turns over. A limit is enough to avoid it, even if the
  mouse jumps over the whole window at once.
- **The wheel multiplies.** Each step changes the distance by a tenth of itself, so a step feels the same from near
  and from far. The distance stays between 3 and 25 units.

## Worth trying

Pull the mouse down as fast as you can. The camera stops above the scene and stays upright.

## Start

In the main folder:

```
./build mouse_control
mouse_control/build/mouse_control
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
mouse_control/build/mouse_control --render doc/mouse_control.png --size 480x270
```

## Keys

```
Camera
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

The middle of the scene is fixed. Turning goes only around the vertical axis, so the picture cannot be tilted.

## Literature

- [M. Chen, S. J. Mountford, A. Sellen: A study in interactive 3-D rotation using 2-D control devices, 1988](https://doi.org/10.1145/54852.378497): compares several ways to turn a scene with a mouse
- [GLFW: Input guide](https://www.glfw.org/docs/3.3/input_guide.html)
