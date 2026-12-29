# volumetric-clouds

A small laboratory for clouds: a landscape under a sky, and in it a box of clouds that are calculated live by ray marching
through tiling three-dimensional Worley noise. Move the camera and the sun, change the clouds until they look right, and keep
the result as a preset or as a picture.

![Fair weather](docs/fair-weather.png)
![Closed layer at sunset](docs/sunset.png)

Both pictures come from the program itself:

    volumetric-clouds --render docs/fair-weather.png --size 640x360 --renderer cpu
    volumetric-clouds --preset closed-layer --render docs/sunset.png --size 640x360 --renderer cpu

## Build

You need a C++20 compiler and CMake 3.16 or newer. Qt 6 is needed for the window, zlib for PNG pictures, GoogleTest for the
tests. Each of the three may be missing: without Qt the program still renders pictures with the processor, without zlib it
writes PPM and PFM, without GoogleTest only two small tests are built. Nothing is downloaded.

| System | Packages |
|---|---|
| Debian, Ubuntu | `g++ cmake qt6-base-dev libgl-dev zlib1g-dev libgtest-dev xvfb` |
| Fedora | `gcc-c++ cmake qt6-qtbase-devel zlib-devel gtest-devel xorg-x11-server-Xvfb` |
| Arch | `base-devel cmake qt6-base zlib gtest xorg-server-xvfb` |

The program was built and run on Ubuntu 24.04; the package names for Fedora and Arch were not tried.

    cmake -S . -B build
    cmake --build build -j2
    ctest --test-dir build --output-on-failure
    cmake --install build --prefix ~/.local

Installing puts the program, a desktop entry and an icon (drawn by the program) under the prefix.

## Use

    volumetric-clouds                                     # the window
    volumetric-clouds --preset dusk --render dusk.png --size 1280x720
    volumetric-clouds --set sun.elevation=4 --set cloud.coverage=0.7 --render evening.png
    volumetric-clouds --render frame%03d.png --frames 50 --interval 0.5
    volumetric-clouds --terrain hills.pgm
    volumetric-clouds --info

`--help` lists all options. Status 0 is a normal end, 1 means no display, OpenGL too old or not enough memory, 2 wrong use, a
wrong value or a file that cannot be read or written. A picture appears only when it is complete; until then a
file that was there before stays as it is. After SIGINT or SIGTERM `--render` ends with status 130 or 143.

    $ volumetric-clouds --set cloud.density=abc --render a.ppm
    volumetric-clouds: cloud.density must be a number from 0 to 10, not 'abc'
    Try --help.

### The window

| Input | Effect |
|---|---|
| drag with the left button | look around |
| W A S D | fly forwards, left, backwards, right (the places of the keys, also on French or German keyboards) |
| Space, Ctrl or C | up, down |
| Shift | twice as fast |
| mouse wheel | change the speed |
| R | camera back to its start |
| P, T | clouds move or stand still, sun travels or stands still |
| Tab | hide or show the settings |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+O, Ctrl+S, Ctrl+P | open a preset, save a preset, save the picture |
| Ctrl+Q | quit |
| F1 or ? | show the keys |

Every setting has a slider and a field (a point or a comma may be used); a double click on its name gives the start value
back, the tooltip explains it. The line below the picture shows pictures per second, the resolution of the clouds and their
time. While the camera moves the clouds may be calculated with fewer pixels; the "View" menu fixes the resolution.

The window needs OpenGL 3.3. If that is not there, the program says what it found and points to
`--render FILE --renderer cpu`.

### Presets and pictures

Built in: `fair-weather` (the start), `dusk`, `closed-layer`, `thunderstorm`, `veil`, `night`. A preset file is text, one
`key = value` per line, `#` begins a comment, the first key is `version = 1`. It holds all settings, camera, sun, seed, time
and the name of a terrain file; the same file gives the same picture again. An error names file, line and key and changes
nothing; an unknown key only gives a warning. The window keeps the last settings in
`$XDG_CONFIG_HOME/volumetric-clouds/last.preset` (else `~/.config/...`).

The ground comes from the seed, or from a grey picture in the PGM format (P5, 8 or 16 bit, at most 8192 points per side).

## Settings

The sun is given by its elevation (the "latitude" of the light) and its azimuth (the "longitude"). There is no setting for
the step length, which follows from the number of steps and the way through the volume, and none to invert the density.

| Key | Start | Range | Meaning |
|---|---|---|---|
| `cloud.coverage` | 0.55 | 0 to 1 | Coverage: Amount of clouds: 0 is a clear sky, 1 a closed layer |
| `cloud.density` | 1 | 0 to 10 | Density: How thick the clouds are; multiplies their density everywhere |
| `cloud.offset` | 0 | -1 to 1 | Density offset: Added to the density before it is cut off at 0; moves the surface of the clouds |
| `cloud.roundness` | 0.5 | 0 to 1 | Round tops: 0: as thick above as below, 1: flat below and round above |
| `cloud.erosion` | 0.35 | 0 to 1 | Details: How much the detail texture takes away from the edges |
| `cloud.softness` | 0.2 | 0.02 to 0.5 | Soft border: The part of the volume, from each face, in which the clouds fade away |
| `cloud.albedo` | 1 | 0 to 1 | Brightness: The part of the light that a droplet sends on; the rest is swallowed |
| `sun.elevation` | 38 | -90 to 90 | Elevation [degrees]: Height of the sun above the horizon; below 0 it is night |
| `sun.azimuth` | 235 | 0 to 360 | Azimuth [degrees]: Direction of the sun: 0 is towards +z, 90 towards +x |
| `sun.strength` | 1 | 0 to 5 | Strength: Brightness of the sun, and of the sky that it lights |
| `sun.red` | 1 | 0 to 1 | Red: Red part of the sunlight above the atmosphere |
| `sun.green` | 1 | 0 to 1 | Green: Green part of the sunlight above the atmosphere |
| `sun.blue` | 1 | 0 to 1 | Blue: Blue part of the sunlight above the atmosphere |
| `sun.size` | 0.6 | 0.1 to 10 | Apparent size [degrees]: Diameter of the sun disc |
| `sky.stars` | 1 | 0 to 4 | Stars: Brightness of the stars at night |
| `light.absorption` | 0.75 | 0 to 4 | Absorption: How much the cloud weakens the sunlight on its way to a place inside; 1 is as much as on the way to the eye |
| `light.minimum` | 0.01 | 0 to 1 | Minimum light: No part of a cloud gets less than this share of the sunlight |
| `light.ambient` | 1 | 0 to 4 | Light from the sky: Light that comes from all sides of the sky |
| `light.scattering` | 0.5 | 0 to 1 | Scattered light: The share of the light that reaches the inside after many scatterings and is weakened much less |
| `light.forward` | 0.72 | 0 to 0.95 | Forward scattering: 0: the same in all directions, near 1: bright edges in front of the sun |
| `light.backward` | 0.2 | 0 to 0.95 | Backward scattering: The same for light that is thrown back towards the sun |
| `light.backward-share` | 0.5 | 0 to 1 | Share of backward: How much of the light follows the backward part |
| `time` | 0 | 0 to 86400 | Time [s]: The moment of the movement of the clouds |
| `wind.direction` | 80 | 0 to 360 | Direction [degrees]: Where the wind blows to: 0 is towards +z, 90 towards +x |
| `wind.speed` | 0.02 | 0 to 1 | Speed [units/s]: Speed of the clouds |
| `wind.detail-speed` | 0.03 | 0 to 1 | Speed of details [units/s]: Speed of the detail texture |
| `volume.x` | 0 | -20 to 20 | Position x [units]: Centre of the box that holds the clouds |
| `volume.y` | 0 | -20 to 20 | Position y [units]: Centre of the box that holds the clouds |
| `volume.z` | 0 | -20 to 20 | Position z [units]: Centre of the box that holds the clouds |
| `volume.width` | 5 | 0.1 to 40 | Width (x) [units]: Size of the box |
| `volume.height` | 1 | 0.1 to 40 | Height (y) [units]: Size of the box |
| `volume.depth` | 5 | 0.1 to 40 | Depth (z) [units]: Size of the box |
| `shape.x` | 0 | 0 to 1 | Shift x: Shifts the texture; 1 is its whole length |
| `shape.y` | 0 | 0 to 1 | Shift y: Shifts the texture; 1 is its whole length |
| `shape.z` | 0 | 0 to 1 | Shift z: Shifts the texture; 1 is its whole length |
| `shape.scale` | 0.4 | 0.05 to 10 | Scale [per unit]: How often the texture fits into one unit; larger numbers give smaller clouds |
| `shape.roughness` | 0.5 | 0 to 1 | Roughness: Weight of the medium cells against the coarse ones, and of the fine cells against the medium ones |
| `detail.x` | 0 | 0 to 1 | Shift x: Shifts the texture; 1 is its whole length |
| `detail.y` | 0 | 0 to 1 | Shift y: Shifts the texture; 1 is its whole length |
| `detail.z` | 0 | 0 to 1 | Shift z: Shifts the texture; 1 is its whole length |
| `detail.scale` | 2.2 | 0.1 to 40 | Scale [per unit]: How often the texture fits into one unit; larger numbers give smaller details |
| `detail.roughness` | 0.6 | 0 to 1 | Roughness: Weight of the medium cells against the coarse ones, and of the fine cells against the medium ones |
| `terrain.level` | -0.9 | -20 to 5 | Level [units]: Height of the lowest valley |
| `terrain.height` | 0.8 | 0 to 10 | Height of hills [units]: From the lowest valley to the highest top |
| `terrain.extent` | 24 | 2 to 200 | Extent [units]: Length of the field of heights; behind it the hills are repeated |
| `terrain.visibility` | 14 | 1 to 100 | Visibility [units]: Distance at which the haze hides most of the ground |
| `seed` | 1 | 0 to 2147483647 | Seed: Another number gives other clouds, hills and stars |
| `camera.x` | 0 | -50 to 50 | Position x [units]: Position of the camera |
| `camera.y` | -0.35 | -50 to 50 | Position y [units]: Position of the camera; it always stays above the ground |
| `camera.z` | 4.2 | -50 to 50 | Position z [units]: Position of the camera |
| `camera.yaw` | 180 | 0 to 360 | Direction [degrees]: Where the camera looks to: 0 is towards +z, 90 towards +x |
| `camera.pitch` | 7 | -90 to 90 | Inclination [degrees]: 90 looks straight up, -90 straight down |
| `camera.view` | 45 | 5 to 120 | Angle of view [degrees]: Angle between the upper and the lower edge of the picture |
| `picture.exposure` | 0 | -10 to 10 | Exposure [stops]: One more makes everything twice as bright |
| `picture.gamma` | 2.2 | 1 to 4 | Gamma: The last step, for the screen; larger numbers make dark parts brighter |
| `quality.steps` | 96 | 8 to 1024 | Steps: Samples on the way through the volume; more are slower and show finer parts |
| `quality.light-steps` | 8 | 1 to 64 | Steps to the sun: Samples on the way from each place to the sun |
| `quality.shape-size` | 128 | 8 to 256 | Size of shape texture [texels]: Points per axis of the shape texture |
| `quality.detail-size` | 64 | 8 to 256 | Size of detail texture [texels]: Points per axis of the detail texture |

Each texture has four channels `r`, `g`, `b`, `a`. For every channel there are three cell counts and a weight, for example
`shape.r.fine`, `shape.r.medium`, `shape.r.coarse` (1 to 64) and `shape.r.weight` (0 to 10), and the same for `detail.`.
`--list-settings` shows their start values.

## How it works

* `core/` is a library without Qt and OpenGL: noise, sky, terrain, clouds, settings, presets, pictures. Its renderer on the
  processor is the reference.
* `gpu/` draws the same scene with GLSL 3.30 shaders: background (ground, sky, sun, stars), clouds, composition.
* `gui/` is the Qt window, `cli/` the command line.

The noise is calculated by the processor and uploaded, so both renderers use the same texels. The sky is single scattering in
an exponential atmosphere (Rayleigh and Mie, with ozone absorption). In the clouds light is absorbed after Beer and Lambert,
scattered with a mix of two Henyey-Greenstein lobes, and a second march towards the sun gives the shadow inside; a setting
adds a weakly absorbed share that stands for multiple scattering. In every step the
density is looked up four times and the light once, because the edge of a cloud changes faster than its light. The start of
each ray is shifted by a fixed 8 x 8 pattern, which hides the steps without flicker.

## Speed

Measured on a virtual machine with 4 processors (Intel Xeon, 2.1 GHz) that was busy with other work: the start preset with
`--renderer cpu` takes 4.4 s at 320x180 and 5.7 s at 640x360 (both include making the textures and the hills). No graphics
chip was available; with Mesa's software renderer the window is slow (about 6 pictures per second in one run at 1000x640,
clouds at 25 % per axis). The time from the start of the program to the first picture was not measured,
nor whether it reaches 30 pictures per second at 1280x720 on integrated graphics.

## Tests

`ctest` covers rays, absorption, phase function and exact results for a uniform cloud, the noise and its tiling, terrain and
height files, sky and stars, every setting, random settings, presets, the command line with full and unwritable files, and,
on a display (a virtual one through `xvfb-run` if present), the window, a display scaling of 150 %, an OpenGL that is too old
and the agreement of both renderers.

Not covered by a test: starting under Wayland (no compositor in the test environment), what happens to the objects of the
graphics card on a resize beyond the absence of OpenGL errors, and whether an outline is visible along the hills (judged by
eye in rendered pictures).

## Limits

* Pictures up to 16384 x 16384, textures up to 256 texels per axis, 8 to 1024 steps.
* One box of clouds; no clouds shadow each other beyond it, and the sky is not darkened by them.
* The ground shadows of the clouds are calculated for each pixel and follow the chosen number of steps to the sun.
* Behind the field of heights the hills repeat (a loaded picture is mirrored).
* The window was only run on X11 with Mesa's software renderer, not on Wayland, Windows, macOS or a graphics chip; of the
  display scalings only 150 % is tested.
