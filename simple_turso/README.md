# lanthorn

A small real-time 3D renderer for scenes with many lights and shadows: a C++17 library, a viewer to walk through scenes, and
commands that draw, measure and check without a window.

![A courtyard with columns, a turning ring, a walking figure and coloured lamps](docs/courtyard.png)

The picture was made from [examples/courtyard.scene.json](examples/courtyard.scene.json):

    lanthorn render examples/courtyard.scene.json -o docs/courtyard.png --size 800x450 --ssao --shadows soft

All shapes, textures, the walking figure and the letters on the screen are computed by the program. It needs no data files; the
shaders are built into it.

## Build

On Ubuntu 24.04:

    sudo apt install cmake g++ libpng-dev libgl-dev libegl-dev libsdl2-dev libgtest-dev xvfb
    cmake -S . -B build && cmake --build build -j
    ctest --test-dir build --output-on-failure
    cmake --install build --prefix /some/where

| Layer | Needs | Without it |
|---|---|---|
| core: scenes, questions, planning of pictures, files | libpng, threads | nothing builds |
| drawing with OpenGL 3.3 core | `GL/glcorearb.h` (libgl-dev) | left out |
| pictures without a screen | EGL | `render` and `bench` end with status 1 |
| window | SDL2 | `view` ends with status 1 |

If GoogleTest is not installed, the build of the tests downloads version 1.14.0; `-DBUILD_TESTING=OFF` avoids that.

## Use

    lanthorn view [SCENE]            opens a window
    lanthorn render [SCENE] -o FILE  draws pictures without a window
    lanthorn bench [SCENE]           measures; --core without OpenGL
    lanthorn check FILE...           checks files
    lanthorn info FILE               describes a file
    lanthorn convert IN OUT          scene to .json or .bin, model to .obj, picture to .png
    lanthorn help [COMMAND]          help; also --help, --version

SCENE is `rooms` (the default), `boxes`, `crowd` or the path of a scene file.

    $ lanthorn info examples/courtyard.scene.json
    scene: 25 objects (1 groups, 19 models, 4 lights, 1 cameras)
    16 meshes, 5 materials, 2 animations
    5745 vertices and 5504 triangles in all models

    $ lanthorn check typo.scene.json
    lanthorn: warning: typo.scene.json: objects[0].postion: unknown, did you mean position?
    typo.scene.json: ok

    $ lanthorn render --size 8x8 -o x.png
    lanthorn: --size: '8' is not a number from 16 to 16384

| Option | Meaning | Default, range |
|---|---|---|
| `--size WxH` | size of picture or window | 1280x720, 16x16 to 16384x16384 |
| `--shadows off\|normal\|soft` | shadows | normal |
| `--ssao`, `--no-occlusion` | ambient occlusion on, occlusion culling off | off, on |
| `--threads N\|auto` | threads with the main one | one per processor, 1 to 64 |
| `--camera X,Y,Z,YAW,PITCH`, `--fov DEG` | view | from the scene; fov 1 to 170 |
| `--time S` | time of the animations | 0 |
| `--frames N`, `--fps N` | `render`: files `name-0001.png` and so on; `view`: ends after N frames | 1, 30 |
| `--count N` | plants, boxes or figures of a built-in scene | 10000, 63001, 500; 0 to 1000000 |
| `--seed N` | places in built-in scenes | 1 |
| `--stats FILE\|-` | one CSV row per frame | off |
| `--fullscreen`, `--no-vsync` | window | off, on |
| `--warmup N`, `--core` | `bench` | 30, off |
| `--data DIR` | another folder for the files of a scene; may be repeated | |
| `--gl-check` | stop at the first OpenGL error | off |
| `-v`, `-q` | more messages, errors only | |

Exit status: 0 success, 1 no display or OpenGL, 2 wrong use, 3 a file is missing, damaged or cannot be written.

### In the window

| Input | Effect |
|---|---|
| W A S D, E and Q or Page Up and Page Down | walk, rise and sink (Shift: ten times faster; `+` `-` change the speed) |
| mouse | look around, 0.1 degree per pixel; Tab releases and captures the mouse |
| F1 F2 F3 | rooms, boxes, crowd |
| Space | stop and continue the movement |
| 1 | shadows off, normal, soft |
| 2, 3 | ambient occlusion, occlusion culling |
| 4, 5 | boxes of objects and lights, shadow maps in a corner |
| H, P, R | figures and help, save a picture, start view |
| F, V, Escape | full screen, vertical synchronisation, end |

Each switch shows its new state for two seconds; H shows all of them. A small white ball marks what is in the middle of the picture.

## Scene files

Strict JSON, usually named `*.scene.json`, or a binary form (`.bin`: a mark, version, length, the same content and a checksum).
Units are metres, angles degrees, x to the right, y up, z away from the viewer.

```json
{ "format": "lanthorn-scene", "version": 1,
  "camera": { "position": [0, 2, -8], "yaw": 0, "pitch": 5, "fov": 45 },
  "ambient": [0.1, 0.1, 0.1],
  "materials": { "clay": { "color": [0.8, 0.4, 0.3], "specular": [0.2, 0.2, 0.2], "shininess": 16 } },
  "objects": [
    { "name": "floor", "mesh": { "shape": "box", "size": [20, 1, 20] }, "position": [0, -0.5, 0], "material": "clay" },
    { "name": "lamp", "light": "point", "position": [0, 2, 0], "range": 10, "color": [1, 1, 1], "shadows": true } ] }
```

| Where | Members |
|---|---|
| file | `format`, `version`, `camera`, `ambient`, `background`, `fog` (`color`, `start`, `end`), `limits` (`low`, `high`), `materials`, `meshes`, `animations`, `objects` |
| material | `color`, `alpha`, `specular`, `shininess`, `glow`, `picture`, `normals` (each `{"file":...}` or `{"pattern","size","seed"}`), `repeat`, `blend` (replace, alpha, add, multiply), `sides` (front, back, both), `depth_test`, `depth_write`, `depth_offset`, `lit` |
| mesh | `shape` (box, cone, cylinder, figure, plane, plant, sphere, torus) with `size`, `detail`, `repeat`, `seed`; or `file`; `materials` |
| animation | `movement` (turn, walk); or `file`, `take` |
| any object | `name`, `position`, `rotation` (w x y z) or `angles` (yaw, pitch, roll), `scale`, `layer`, `visible`, `bone`, `children`, `animations` |
| model | `mesh` (name or inline), `material` or `materials`, `shadows`, `draw_distance`, `fade` |
| light | `light` (point, spot, directional), `color`, `specular`, `range`, `angle`, `shadows`, `bias`, `shadow_size`, `shadow_distance`, `draw_distance`, `fade` |
| camera object | `"type": "camera"`, `fov`, `near`, `far`, `parallel`, `height`, `flipped`, `layers`, `view` |
| entry of `animations` | `animation`, `time`, `weight`, `layer`, `speed`, `loops`, `running`, `start`, `weights` |

Patterns: bark, bricks, checker, cloth, leaves, plaster, slabs. Unknown members give a warning; objects of an unknown `type` are
left out with their children; wrong types and missing files are errors (the window shows a box or a chequered surface instead).
Files are looked for beside the scene, then in the `--data` folders; names are relative and cannot leave the folder.
`static` is accepted and ignored.

## Models and pictures

* **Wavefront OBJ with MTL**: positions, normals, texture coordinates, convex polygons, negative numbers, several materials, names
  with spaces. Missing normals are computed. Other lines are counted and reported.
* **Binary models and animations** with the marks `UMDL` and `UANI`: triangle lists, strips and fans, bones, levels of detail.
  Morphs, lines and points are refused.
* **Pictures**: PNG (8 and 16 bits, grey, grey with alpha, RGB, RGBA, palette), DDS (DXT1, DXT3, DXT5, RGBA), KTX 1 (the same),
  at most 16384 per side. Compressed pictures are unpacked by the library.

## Library

[examples/draw.cpp](examples/draw.cpp) builds a scene, asks which object a ray hits and writes a picture:

    cmake -S examples -B build-example -DCMAKE_PREFIX_PATH=/some/where && cmake --build build-example
    $ build-example/draw
    the ray hits after 2.50 units

The headers are in `include/lanthorn`: `scene.h` (tree of objects, rays, view volumes), `builtin.h`, `scene_file.h`, `frame.h`
(what a picture consists of), `renderer.h` (drawing into any OpenGL 3.3 context, and `Headless` for one without a screen),
`mesh.h`, `picture.h`, `animation.h`, `pool.h`, `shader_text.h` (shader files with includes and defines). The drawing target is
`lanthorn::render`, the rest `lanthorn::core`. Errors are thrown as `lanthorn::Error`.

A ray counts both sides of a triangle: from inside a closed body it hits the far side.

## How it works

* Objects are in a tree; a tree of boxes over them answers rays and view volumes.
* A picture is planned without the graphics card: visible models with their level of detail, the lights of every 32 pixel tile
  (no limit per tile), and a place in one shadow atlas of 4096 x 4096 for every face of a shadow map. A face is drawn again only if
  something that goes into it changed. If the atlas is too small, maps shrink, and at last the lights that are smallest on the screen
  lose their shadow.
* Point lights fall off with `1 - (d/r)^2`; spot lights in addition linearly with the cosine to half of their angle. Surfaces use
  Blinn's specular term. The sum is kept in 16-bit floating point and clamped only at the end.
* Directional lights have two cascades. Shadow edges are filtered over several samples, each against the depth of the surface there.
* Occlusion culling groups small objects into cells of 24 units, draws the depth of what was seen last time, asks the graphics card
  about the box of every cell, and only then draws the picture, so it does not depend on what was seen before.
* The same pictures and answers come out with any number of threads.

## Measured

Intel Xeon at 2.10 GHz (virtual machine, 4 processors), no graphics card, Mesa 25.2.8 llvmpipe, GCC 13.3, Release. The machine was
shared and busy (load 8 to 12), so these are rough figures.

| `lanthorn bench`, 640x360, 30 frames | median per frame |
|---|---|
| `rooms` | 144 ms, of which collecting 13 ms and the picture 128 ms |
| `crowd` | 304 ms, of which shadow maps 127 ms and the picture 160 ms |

| `lanthorn bench --core`, median per frame | 1 thread | 2 threads | 4 threads |
|---|---|---|---|
| `boxes`, 63001 turning boxes | 20 ms | 20 ms | 20 ms |
| `crowd`, 500 figures | 1.5 ms | 1.4 ms | 1.5 ms |

On this busy machine, where four threads got little more than the time of one processor, more threads did not help, and `boxes`
did not reach 16 ms per frame.

## Limits

* No glTF models; no ETC1, PVRTC or PVR pictures; no cube maps or volume pictures.
* At most 4096 point and spot lights and 8 directional lights in view (the brightest are kept), 256 bones per mesh.
* The largest picture depends on the driver; the one above refused 16384 x 16384.
* Scenes with meshes or animations that were made by a program cannot be saved, and neither can one whose file names are absolute
  or lead out of their folder: the loader takes neither.
* Surfaces that are mixed with what is behind them are sorted by the middle of their object.
* Tried only with Mesa's software driver, the window only on a virtual X display: not on a real graphics card, not with a scaled
  display, and keys and mouse were not operated by the tests.

## Tests

`ctest --test-dir build` runs the mathematics, rays, culling, animation, files (also cut and changed ones), planning, pictures
without a screen compared with calculated brightness and with each other, the commands, and, with `xvfb-run`, the window for a few
frames.
