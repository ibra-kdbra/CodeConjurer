# Trigonometric Functions

A program that shows the graphs of sine, cosine, tangent, arc sine, arc cosine and arc tangent. Switch the functions on and off, compare them, read
values with the mouse or the keyboard, zoom in, and follow a point on the curves or on the unit circle. The same pictures and exact tables of values can be written
to files, also on a computer without a display.

![Graphs of all six functions](doc/graph.png)

This picture was made with

```sh
./build/TrigonometricFunctions --render doc/graph.png --functions all --size 1000x640
```

## Build

The program needs a C++17 compiler and CMake 3.16 or newer. On Ubuntu 24.04:

```sh
sudo apt install build-essential cmake libpng-dev libglfw3-dev libgl-dev
sudo apt install xvfb libxml2-utils     # only for all of the tests
cmake -S . -B build
cmake --build build
./build/TrigonometricFunctions
```

Without GLFW or OpenGL the window is left out, and without libpng the PNG files. CMake says so, and everything else is built and tested.

| CMake option | Meaning | Default |
|---|---|---|
| `TRIG_WINDOW` | build the window | `ON` |
| `TRIG_PNG` | write PNG files | `ON` |
| `TRIG_SANITIZE` | sanitizers, for example `address,undefined` | none |
| `BUILD_TESTING` | build the tests | `ON` |

`cmake --install build --prefix ~/.local` installs the program, an icon and an entry for the menu of the desktop. The installed program needs no other files.

## Window

| Key or mouse | Effect |
|---|---|
| `S` `C` `T` | sine, cosine, tangent on or off |
| `I` `O` `A` | arc sine, arc cosine, arc tangent on or off |
| `N`, Delete | all functions off |
| `M` | next animation: point, unit circle, none |
| `P`, space | pause the animation and go on from the same place |
| `U` | radians or degrees |
| `G` | grid and asymptotes on or off |
| arrow keys, drag | move the visible part |
| `+` `-`, wheel | zoom; the wheel zooms at the pointer, with Shift only x, with Ctrl only y |
| Home, `0`, double click | back to the first view |
| Tab, Shift+Tab | read values at the next or previous mark |
| `,` and `.` | read values one pixel to the left or right |
| F12 | write the picture as a PNG file |
| `H`, F1 | open and close a page with these keys |
| `Q`, Escape | end |

Small and capital letters do the same. The legend at the top shows the colour of each function and whether it is on, and a click on one of its entries is the same as its key.

- **Reading values.** Under the mouse pointer the program shows x, y and the value of each visible function, or that it is not defined there. The values belong to the rounded
  x that is shown. Tab goes from mark to mark, where the values are exact: at 90° the sine is 1 and the tangent is not defined.
- **Tracing point.** A point runs along the curves from left to right in 5 seconds. The part behind it is bright, the rest is faint.
- **Unit circle.** The circle beside the graph shows the angle and its sine, cosine and tangent as lines in the colours of the curves. One pass takes 10 seconds. If only inverse
  functions are on, the circle shows the angles that they give.
- **F12** writes `TrigonometricFunctions-1.png` into the current directory, or the next number that is free. Without libpng it is a PPM file.

An animation depends on the time only, not on the speed of the computer. While nothing moves, nothing is drawn.

## Command line

```
TrigonometricFunctions [OPTIONS]                 open the window
TrigonometricFunctions --render FILE [OPTIONS]   write one picture; needs no display
TrigonometricFunctions --table [OPTIONS]         write a table of values; needs no display
```

| Option | Meaning | Default |
|---|---|---|
| `--functions LIST` | `sin cos tan asin acos atan` separated by commas, or `all`, or `none` | `sin` |
| `--x MIN:MAX` | visible part, or range of the table | `-2pi:2pi` |
| `--y MIN:MAX` | visible part | both axes have the same scale |
| `--unit NAME` | `radians` or `degrees` | `radians` |
| `--size WxH` | size of window or picture, `64x64` to `16384x16384` | picture `1280x720`; window the same, but at most 90 percent of the screen |
| `--theme NAME` | `dark`, or `light` for printing | `dark` |
| `--animation NAME` | `none`, `trace` (point) or `circle` | `none` |
| `--time SECONDS` | moment of the animation in the picture, or where the window begins; 0 to 1000000000 | `0` |
| `--step N` | distance of two rows of the table | a tenth of a large mark |
| `--format NAME` | picture: `png`, `svg` or `ppm`; table: `text` or `csv` | from the end of the file name; `text` |
| `--help`, `--version` | help, version | |

Numbers are decimal or contain `pi`: `-1.5`, `2pi`, `0.5pi`, `pi/2`, `-3pi/4`. An option can also be written as `--name=VALUE`, and `--` ends the options.
The file name `-` means the standard output and needs `--format`. A file is replaced only when the new one is complete.

The exit status is 0 for success, 1 if something could not be done (no display, a file cannot be written, a closed pipe) and 2 for wrong use.

### Examples

```sh
# curves for a text, with letters and lines that stay sharp at every size
./build/TrigonometricFunctions --render curve.svg --functions sin,asin

# a work sheet in degrees
./build/TrigonometricFunctions --render sheet.png --theme light --functions sin,cos --unit degrees --x -360:360

# the unit circle after 1.5 seconds
./build/TrigonometricFunctions --render circle.png --animation circle --time 1.5 --functions sin,cos,tan
```

```
$ ./build/TrigonometricFunctions --table --functions sin,tan --unit degrees --x 0:180 --step 45
                  x                sin                tan
                  0                  0                  0
                 45     0.707106781187                  1
                 90                  1                  -
                135     0.707106781187                 -1
                180                  0                  0
$ ./build/TrigonometricFunctions --table --functions sin,acos --x 0:2 --step 0.5 --format csv
x,sin,acos
0,0,1.57079632679
0.5,0.479425538604,1.0471975512
1,0.841470984808,0
1.5,0.997494986604,
2,0.909297426826,
$ ./build/TrigonometricFunctions --functions sinus
TrigonometricFunctions: option --functions: 'sinus': expected names separated by commas: sin cos tan asin acos atan, or all, or none
```

## Angles and numbers

For sine, cosine and tangent the angle is on the x axis, for the inverse functions it is on the y axis.

- In radians both kinds fit on the same axes. In degrees each axis gets a second scale when both kinds are on, and captions say which one belongs to which functions.
- `--x` is an angle, unless all chosen functions are inverse functions. `--y` is an angle only if all of them are. With `--unit degrees` angles are written in degrees, and `pi`
  is refused.
- In a table every function takes the number in the first column in its own meaning: in degrees `sin` takes 90 as 90°, while `asin` takes 1 as a number and gives 90.
- Marks on an angle axis are parts of pi, or 30°, 45°, 90° and so on. If the limits are given as decimal numbers in radians, the marks are decimal too.
- Without `--x` the rows of a table are the multiples of the step between -2pi and 2pi, or between -360 and 360 degrees.
- Values have twelve significant digits. A value that is not defined is an empty field in CSV and `-` in text.

## Tests

```sh
ctest --test-dir build --output-on-failure
```

The tests compare the curves with the exact functions in random views, check marks, texts, pixels, files, wrong input and the state of the window, start the finished program,
and open real windows on virtual screens of three sizes. They take about half a minute. Without `xvfb-run` the tests with windows are left out, and without `xmllint` the check
that SVG files are well-formed.

With the sanitizers of GCC or Clang:

```sh
cmake -S . -B build-sanitize -DTRIG_SANITIZE=address,undefined
cmake --build build-sanitize
ctest --test-dir build-sanitize --output-on-failure
```

## Limits

- The visible part is 0.000001 to 1000000 wide, and its middle is at most 1000000 away from the origin.
- A table has at most 10 million rows.
- The curves are drawn by the processor. An animation in a window of 900 x 600 needs about a quarter of a processor core, larger windows need more.
- The largest PNG file, 16384 x 16384, takes about 15 seconds.
- Below 480 x 320 the texts become too small to read or are left out. A curve gets no name beside it if there is no free place.
- The program was tested on Ubuntu 24.04 with GCC 13 and Clang 18, on virtual screens with software rendering. Real graphics cards, Windows and macOS were not tested.

## Source code

| Folder | Content |
|---|---|
| `lib/trig` | functions, marks, curves, drawing in memory, files, tables, state of the window; needs no display |
| `app` | command line |
| `window` | the window with GLFW and OpenGL |
| `tests` | tests |
| `data` | icon and menu entry |
