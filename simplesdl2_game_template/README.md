# simplesdl2_game_template

A start for a real-time strategy game in C++20 with SDL2. Units are selected with the mouse, sent to a place, and find their
way around walls and around each other. They take shortest ways, stand side by side at the target and never come to rest on
top of each other. Everything on the screen, also the letters, is drawn by the program.

![Twelve units go through an opening in a wall](doc/gate.png)

The parts are separate: the simulation is a library that knows nothing about windows, the controls turn inputs into orders,
and the drawing can be replaced for every kind of unit.

## Build

You need a compiler for C++20 (GCC 13 and Clang 18 were tried), CMake 3.16 or newer and SDL2.

| System | Packages |
|---|---|
| Debian, Ubuntu | `sudo apt install cmake g++ libsdl2-dev` |
| Fedora | `sudo dnf install cmake gcc-c++ SDL2-devel` |
| Arch | `sudo pacman -S cmake gcc make sdl2-compat` |

It was built and tested on Ubuntu 24.04. The names for the other systems were not tried.

```
cmake -S . -B build
cmake --build build -j
build/game
```

Press `N` a few times with the mouse at different places, draw an area around the units and click somewhere with the right
button. For more, start with one of the example maps, which the build writes: `build/game --map build/maps/labyrinth.map`.

`ctest --test-dir build -j2` runs the tests; they need no display. `cmake --install build --prefix FOLDER` installs the program, the
simulation library with its headers and the example maps. Without SDL2 (or with `-DGAME_WITH_WINDOW=OFF`) the simulation, the
scripts and their tests are still built, but there is no window and there are no pictures.

## Controls

| Input | Effect |
|---|---|
| left click | selects a unit; on empty ground nothing is selected any more |
| Shift + left click | adds or removes a unit |
| left drag | selects all units that the area touches; with Shift they are added |
| double click | all visible units with the same size, speed, colour and kind |
| Ctrl + A | all units |
| Ctrl + 1 ... 9, then 1 ... 9 | store and recall groups |
| right click | the selected units go there; on a unit: to the nearest free place beside it |
| Shift + right click | they go there afterwards |
| Alt + left drag | moves a unit by hand; also in the edit mode, or always with `--drag-units` |
| S | stop |
| N | a new unit at the mouse or at the nearest free place |
| Delete | removes the selected units |
| E | edit mode: left drag draws a wall, right click removes one |
| Ctrl + S | saves the map (to the file of `--map`, otherwise to `game.map`) |
| P | pause; selecting and giving orders still works |
| arrow keys, middle drag, wheel | move and zoom the view |
| F1 | shows this table |
| Escape | cancels an area, closes the help; twice within a second ends the program |

On keyboards with other letters (Cyrillic, Greek) the keys in the places of the Latin ones count.

An arrow on a unit means that it moves, three dots that its way is closed at the moment, a small square that it hangs at the
mouse. A resting unit has no sign.

## Options

```
game [options]
```

| Option | Meaning |
|---|---|
| `--map FILE` | start with a map |
| `--units N` | start with N units at random places, 0 to 2000 |
| `--seed N` | another number gives other places, default 1 |
| `--size WxH` | size of the window, default 1000x1000 or what fits on the screen |
| `--world WxH` | size of the world if the map does not say it, default 1000x1000 |
| `--drag-units` | dragging a unit moves it, also without Alt |
| `--script FILE` | carries out the commands of a file |
| `--headless` | no window, needs `--script` |
| `--help`, `--version` | |

The status is 0 after a normal end, 1 if no window is possible or if a script expected something else or could not save the map, and 2 for wrong options,
maps and scripts.

## How units behave

- The simulation runs in steps of 1/60 second. The number of pictures per second does not change any result, and the same
  orders in the same steps give the same result. Coordinates are rounded to 1/1024 pixel.
- A resting unit is an obstacle, a moving one is not: moving units pass through each other. They do not avoid each other.
- A single unit goes to the place that was clicked, or to the nearest free place that it can reach. A group gets the
  nearest places one after the other, and its members are distributed so that the ways are short together.
- A place that is somebody's target is taken. It is free again as soon as its owner gets another order.
- When something new stands in the way, the unit looks for another way. If there is none it waits for two seconds, then it
  goes to the nearest place that it can still reach.
- If units cross at the moment when one of them comes to rest, the other one goes on, and out by the nearest side if necessary.
- Resting units can shut a unit in completely. If it has to get a place all the same, it crosses them. Walls are never
  crossed.
- Repeating an order that has just been carried out moves nobody.

Ways are found with A* on a visibility graph: a shortest way around rectangles only bends at their corners. The lines of sight
of a corner are calculated when a search first needs them, with a sweep around the corner, and are kept until something changes there. A
unit with a size becomes a point when all obstacles grow by half of that size.

## Limits

2000 units, 2000 walls, worlds from 100x100 to 20000x20000, units with an edge from 8 to 200 and a speed from 1 to 5000 pixels
per second. Coordinates of walls must lie inside the world. Long calculations are spread over several steps: with 1000 units
and 1000 walls in a world of 10000x10000, an order for all units took about 50 milliseconds and the slowest step 25 on an Intel
Xeon at 2.10 GHz. The test for the speed prints these times and only fails above one second. They hold for a few sizes of
units. Every size has a graph of its own, up to 48 sizes are kept: with 1000 units of 40 different sizes an order for 100 of
them can take over 100 milliseconds, with many more than 48 sizes about a second.

## Maps

A map is a text file. `#` starts a comment.

```
world 1000 1000
wall 480 0 40 600                      # upper left corner, width, height
unit 100 500                           # the centre
unit 200 500 size 30 speed 120
unit 300 500 colour 2b6cb0 kind 1
```

`world` comes first; without it the world has the size of `--world`. What is wrong in a map is reported with its line. Units
that are moving when a map is saved are written at the place where they are going to rest.

## Scripts

A script carries out one command per line. This is meant for tests and demonstrations.

| Command | Meaning |
|---|---|
| `unit X Y ...`, `wall X Y WIDTH HEIGHT` | the same as in a map |
| `mouse move X Y`, `mouse down\|up left\|middle\|right X Y`, `mouse wheel TURNS X Y` | as if the user did it; X and Y are pixels of the window |
| `key NAME`, `key down NAME`, `key up NAME` | `A` to `Z`, `0` to `9`, `Escape`, `Delete`, `F1`, `Left`, `Right`, `Up`, `Down`, `Shift`, `Ctrl`, `Alt`; also `Ctrl+A` |
| `focus lost` | as if another window came to the front |
| `select ID...`, `go X Y`, `then X Y`, `stop` | orders without the mouse; `then` is the order for afterwards |
| `step N` | N steps |
| `rest [SECONDS]` | until every unit rests, at most this simulated time (default 600) |
| `print` | one line for each unit: number, position, state, target |
| `expect ID X Y [TOLERANCE]`, `expect-state ID STATE`, `expect-no-overlap` | checks; if one is not fulfilled, the status is 1 at the end. The usual tolerance is 0.01 |
| `picture FILE.ppm` | writes the present picture |
| `quit` | ends the program |

Units have the numbers 1, 2, 3 ... in the order of their creation. The states are `resting`, `moving`, `waiting` and `held`.
Two clicks at the same place with at most 0.4 s (24 steps)
between them are a double click. A window stays open after the script unless it
ends with `quit`.

```
$ cat way.txt
unit 100 500
unit 500 500
select 1
go 900 500
step 60
print
rest
print
$ build/game --headless --script way.txt
1 297.99 471.72 moving 900.00 500.00
2 500.00 500.00 resting -
1 900.00 500.00 resting -
2 500.00 500.00 resting -
```

## Make your own game

| Folder | Contents |
|---|---|
| `include/muster`, `sim` | the simulation; needs only the standard library |
| `control` | inputs become orders: `commander.cpp` has all controls, `script.cpp` the scripts |
| `view` | the window (`window.cpp`), the picture (`painter.cpp`), letters (`strokes.cpp`) |
| `app` | options and `main` |
| `examples` | `scout.cpp`, a program with two own kinds of units |
| `tools` | the script that writes the example maps |

**A new unit.** Look at [examples/scout.cpp](examples/scout.cpp); start it with `build/scout`. A kind of unit is a `UnitSpec`
and, if a square is not enough, a function that draws it:

```cpp
constexpr int scoutKind = 1;
const UnitSpec scout{.size = 24, .speed = 420, .colour = 0x2B6CB0, .kind = scoutKind};

void drawScout(Brush& brush, const Unit& unit, Point centre, double half) {
    brush.convex({{centre.x, centre.y - half}, {centre.x + half, centre.y + half}, {centre.x - half, centre.y + half}}, unit.spec.colour);
}
```

`Extras` connects this with the game: `looks` says which function draws which kind, and `prepare` is called once before the
start, for example to give a key to the new unit. A program of your own needs two lines in `CMakeLists.txt`:
`add_executable(mine mine.cpp)` and `target_link_libraries(mine PRIVATE app)`.

![A scout, a wagon and a usual unit](doc/scout.png)

**A new order.** Add the key in `Commander::keyDown`, or without touching that file with `Commander::bind`. The function gets the
commander; its `selection()` and `world()` are all you need. An order that sends all selected units to the middle of the world:

```cpp
commander.bind(keyOf('H'), [](Commander& c, double) { c.world().go(c.selection(), {c.world().width() / 2, c.world().height() / 2}); });
```

An order that lasts longer than a moment (patrol, follow, attack) needs a place for its state: keep it in your own class, look
at `World::units()` after each step, and give the next order when a unit rests.

**Another picture.** `Painting` in `view/painter.cpp` draws ground, ways, units, orders and words, one function each. To use
pictures from files, load them there as SDL textures.

**Only the simulation.** The library works without the rest, also from another project after the installation
(`find_package(muster)`, then link with `muster::muster`):

```cpp
#include <cstdio>
#include <muster/world.hpp>

int main() {
    muster::World world(1000, 1000);
    const auto unit = world.addUnit({100, 500});
    world.addWall({480, 0, 520, 600});
    world.go({*unit}, {900, 500});
    while (!world.atRest()) world.step();
    std::printf("arrived after %.2f seconds\n", world.steps() / 60.0);
}
```

This prints `arrived after 4.22 seconds`. `include/muster/world.hpp` describes every function. A world belongs to one
thread at a time; different worlds do not know of each other.
