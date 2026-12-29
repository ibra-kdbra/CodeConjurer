# OpenGL examples

Twenty-four small programs in C++ for Linux. Each shows one technique of real-time graphics, from the first triangle
to clouds and materials described by physics. Start one, move through the scene, switch the technique on and off with
a key, and then read the code that does it. The text in each folder explains the idea in plain words and names the
literature.

Everything in the scenes is calculated by the programs: shapes, textures, letters, landscapes and skies. There are no
model or picture files to load.

| Example | | What is to be seen | Technique |
|---|---|---|---|
| [triangle](triangle/README.md) | <img src="doc/triangle.png" width="160" alt="triangle"> | three corners, two shaders, one draw call | buffers, vertex arrays, blending between corners |
| [rotating_cube](rotating_cube/README.md) | <img src="doc/rotating_cube.png" width="160" alt="rotating_cube"> | a turning cube with six colours | matrices, depth buffer |
| [mouse_control](mouse_control/README.md) | <img src="doc/mouse_control.png" width="160" alt="mouse_control"> | a camera that goes around the scene | angles from the mouse, limits |
| [texture_plane](texture_plane/README.md) | <img src="doc/texture_plane.png" width="160" alt="texture_plane"> | a picture on a turning square | texture coordinates, order of the rows |
| [sphere_light](sphere_light/README.md) | <img src="doc/sphere_light.png" width="160" alt="sphere_light"> | a lamp that circles a sphere | light per facet, per corner, per pixel; spot light |
| [terrain_camera](terrain_camera/README.md) | <img src="doc/terrain_camera.png" width="160" alt="terrain_camera"> | hills to fly over and to walk on | noise, height grid, standing on the ground |
| [bumpmapping](bumpmapping/README.md) | <img src="doc/bumpmapping.png" width="160" alt="bumpmapping"> | a flat square that looks rough | normals from a height function |
| [framebuffer](framebuffer/README.md) | <img src="doc/framebuffer.png" width="160" alt="framebuffer"> | six effects on the finished picture | drawing into textures, blur in two passes |
| [lod_terrain](lod_terrain/README.md) | <img src="doc/lod_terrain.png" width="160" alt="lod_terrain"> | a large land with few triangles | nested rings, corners that slide |
| [shadow_mapping](shadow_mapping/README.md) | <img src="doc/shadow_mapping.png" width="160" alt="shadow_mapping"> | a courtyard with columns | shadow map, seven ways to read it |
| [ambient_occlusion](ambient_occlusion/README.md) | <img src="doc/ambient_occlusion.png" width="160" alt="ambient_occlusion"> | blocks with dark gaps | darkening estimated from depths and normals |
| [grass](grass/README.md) | <img src="doc/grass.png" width="160" alt="grass"> | a meadow in the wind | copies in one call, geometry shader |
| [water](water/README.md) | <img src="doc/water.png" width="160" alt="water"> | a pool with waves | mirror picture, Fresnel, light on the floor |
| [sky](sky/README.md) | <img src="doc/sky.png" width="160" alt="sky"> | a day of one minute | colours of the sky from the height of the sun |
| [particles](particles/README.md) | <img src="doc/particles.png" width="160" alt="particles"> | a camp fire in falling snow | particles without a memory, order of drawing |
| [tree](tree/README.md) | <img src="doc/tree.png" width="160" alt="tree"> | a tree that grows by rules | recursion, random numbers, leaves in the wind |
| [atmospheric_scattering](atmospheric_scattering/README.md) | <img src="doc/atmospheric_scattering.png" width="160" alt="atmospheric_scattering"> | a planet with glowing air | light on its way through air |
| [volumetric_clouds](volumetric_clouds/README.md) | <img src="doc/volumetric_clouds.png" width="160" alt="volumetric_clouds"> | clouds above a town | walking through a volume, shadows of clouds |
| [texture_filtering](texture_filtering/README.md) | <img src="doc/texture_filtering.png" width="160" alt="texture_filtering"> | a checkerboard up to the horizon | mipmaps, anisotropy, sampler objects |
| [tessellation_shader](tessellation_shader/README.md) | <img src="doc/tessellation_shader.png" width="160" alt="tessellation_shader"> | 18 triangles become waves (OpenGL 4.0) | control and evaluation shader |
| [volumetric_light](volumetric_light/README.md) | <img src="doc/volumetric_light.png" width="160" alt="volumetric_light"> | beams of light in fog | view rays through a shadow map |
| [deferred_shading](deferred_shading/README.md) | <img src="doc/deferred_shading.png" width="160" alt="deferred_shading"> | a hall with 48 lamps | storing surfaces first, lighting afterwards |
| [pbr_lighting](pbr_lighting/README.md) | <img src="doc/pbr_lighting.png" width="160" alt="pbr_lighting"> | 49 balls from matt to metal | materials described by physics |
| [magic_effects](magic_effects/README.md) | <img src="doc/magic_effects.png" width="160" alt="magic_effects"> | fire, ice, lightning, circle, aura | added light, glow, breaking lines |

The order goes from simple to difficult, but every example can be read on its own.

## Build

Needed are a compiler for C++17, CMake 3.16 and some libraries. On Debian and Ubuntu:

```
sudo apt install g++ make cmake libglfw3-dev libglm-dev libopengl-dev libgl-dev libegl-dev libpng-dev
```

Then

```
./build triangle     # one example, or several names
./build              # all of them
```

The program is `NAME/build/NAME`, for example `triangle/build/triangle`. The script checks the packages first and
names the missing ones; it installs nothing. If one example cannot be built, it goes on with the others and lists the
failed ones at the end. `./build clean` removes what the compiler made, `./build deepclean` everything that the script
made, and `./build help` prints a short text.

CMake works directly as well, for the collection and for a single folder, inside or outside of the source folder:

```
cmake -S . -B /tmp/examples && cmake --build /tmp/examples        # /tmp/examples/water/water
cmake -S water -B /tmp/water && cmake --build /tmp/water          # /tmp/water/water
```

`cmake --install /tmp/examples --prefix DIR` puts the programs into `DIR/libexec/opengl-examples` and the texts,
pictures and shaders into `DIR/share/doc/opengl-examples`. The programs contain their shaders and run from every
folder.

## Use

```
water/build/water
```

opens a window. The lower line names the mode after each change; `F2` keeps it visible. These keys are the same
everywhere:

| Key | |
|---|---|
| `F1` | list of all keys |
| `F2` | always show the mode |
| `F3` | pictures per second, and figures about the example |
| `F5` | load the shaders again, see below |
| `F12` | save the picture as PNG in the current folder |
| Space | stop and go on |
| Escape | end |

Most examples have a free camera: `W` `A` `S` `D` and `Page Up`, `Page Down` move it, the mouse with the left button,
the arrow keys and `I` `J` `K` `L` turn it, the wheel moves it forward and back, Shift makes it five times as fast,
and `Home` brings it back to the start. In the first five examples the camera turns around the scene. If an example
uses one of these letters for itself, its own meaning counts; `--keys` prints the exact list.

### Options

| Option | |
|---|---|
| `--size WxH` | size of the window or picture, 16x16 to 8192x8192; 1280x720 without the option, or less on a small screen |
| `--fullscreen` | use the whole screen |
| `--mode KEYS` | press these keys at the start, for example `--mode "C M"` |
| `--camera X,Y,Z,TX,TY,TZ` | place of the camera and the point it looks at |
| `--seed N` | start of all random numbers: another land, another tree, other clouds |
| `--samples N` | samples per pixel for smooth edges: 0, 2, 4 or 8; at most what the graphics card offers |
| `--no-vsync` | draw as many pictures as possible |
| `--render FILE` | write one picture and end |
| `--time SECONDS` | start at this moment, 0 to 3600 |
| `--frames N` | end after N pictures and print the mean time per picture |
| `--shaders FOLDER` | take the shaders from this folder |
| `--debug` | print the messages of the driver; status 1 if there is a serious one |
| `--info` | print version and name of the OpenGL driver |
| `--keys`, `--help`, `--version` | print a text; these need neither a display nor OpenGL |

`texture_plane` also has `--image`, `grass` has `--blades` and `particles` has `--particles`.

The exit status is 0 if all went well, 1 if something failed (no display, OpenGL too old, a file that cannot be read
or written) and 2 for a wrong use. Messages go to the standard error output.

### Pictures without a display

```
sky/build/sky --render sunset.png --mode N --size 800x450
```

needs no display and no graphics card; Mesa's software renderer is enough (packages `libegl-mesa0` and
`libgl1-mesa-dri`). A name that ends with `.ppm` gives that format, and `-` writes PPM to the standard output. The
same options give the same picture, byte for byte, on the same driver: the scene moves in fixed steps of 1/240 second
and all random numbers come from the seed. All pictures in this text were made in this way.

### Changing a shader

```
bumpmapping/build/bumpmapping --shaders bumpmapping/shaders
```

Now edit a file in `bumpmapping/shaders`, save it, and press `F5` in the window. If the new version has a mistake, the
message appears with the name of the file and the line, and the old version stays.

## The code

| Folder | |
|---|---|
| `NAME/NAME.cpp`, `NAME/shaders/` | the example. Everything about its technique is here |
| `kit/` | what all of them need: window, keys, camera, options, writing pictures, simple shapes, noise |
| `kit/glsl/` | small pieces for shaders, included with `#include "noise.glsl"` |
| `cmake/` | puts the shaders into the programs |
| `tests/` | see below |

An example is a class with four important functions: `bind` names its keys, `load` makes shaders and meshes, `step`
moves the scene by a fixed time, `draw` makes one picture. `kit/example.h` explains them, and `triangle` is the
shortest example of it. `kit/run.cpp` does the rest, in the window and for `--render`.

The time between two pictures is divided into steps of 1/240 second. So everything moves equally fast at 30 and at 144
pictures per second, and after a pause nothing jumps.

`Program::set` gives a value to a shader. A name that the shader does not have, a wrong type, or an input that nobody
has set is an error with a message, not a black window.

## Tests

```
sudo apt install libgtest-dev libx11-dev xvfb
./build test
```

or `ctest` in a folder made by CMake. The tests need no display and no graphics card. If there is no OpenGL at all,
the tests that need it are skipped and the others still run. The groups can be chosen with `ctest -L NAME`:

| Group | |
|---|---|
| `calculation` | noise, shapes, terrain rings, growth of trees, camera, options, picture files; no OpenGL |
| `opengl` | the program class and single shader functions, compared with the same calculation in C++ |
| `pictures` | every example with each of its keys, in several sizes, and checks of the technique: is the point behind the column darker, is the letter F the right way round, does the blur leave the brightness as it is |
| `window` | every example in a window of a virtual screen: all its keys, changes of size, end with Escape; memory after 2000 pictures |
| `collection` | keys in the texts, installation, the script `build` |

A complete run took 410 seconds of processor time with Mesa 25.2 and its software renderer; how long one has to wait
depends on the number of free processors. On a busy computer it can take a quarter of an hour. `./build test` runs several
tests at once, `ctest` alone one after the other unless it gets `-j`.

## Limits

- Linux with GLVND (`libOpenGL`). Windows and macOS are not supported. The windows were tested with X11 only.
- OpenGL 3.3 is needed, 4.0 for `tessellation_shader`.
- Everything was run with Mesa's software renderer only. The speed on real graphics cards has not been measured. The
  examples with the most work for each pixel are `volumetric_clouds`, `atmospheric_scattering` and `volumetric_light`;
  a smaller `--size` helps.
- With `--shaders` every value that the program sets has to be used by the shaders when the program starts. Later,
  with `F5`, unused values are allowed.
- Pictures of different drivers can differ in single pixels.
- The other limits belong to single techniques and stand in the text of each example.
