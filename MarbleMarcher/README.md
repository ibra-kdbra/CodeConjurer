# MarbleMarcher

Roll a glass marble over a three-dimensional fractal to the flag, as fast as you can. The landscape is calculated while
you play, with detail at every scale, and the marble collides with exactly the shape that you see. There are 36 levels,
from short runs at the beginning to long ones with many ways to fall at the end: five are planets on which down is
towards the centre, nine swing slowly to and fro, and the largest marble is seven times as large as the smallest.

Everything in the picture is calculated too; there are no image files. Rock has layers, cracks, rust and lichen, and the
ground is sand with ripples and pebbles, grass with single blades and flowers, or snow. The detail gets finer the closer
the camera is, and fades before it could flicker. Sun, sky and drifting clouds give the light, and the glass marble
bends and mirrors what is around it.

Holding one direction does not get you to the flag, and neither does heading straight for it: the way leads around,
over or through something. When a level starts, the flag or the column of light above it is in the picture. On the
planets (levels 6, 10, 12, 16 and 17) it is not: there the flag lies behind the horizon, on purpose, and you have to go
looking for it around the planet.

![Round the Rock, Torn Sails, Swaying Arches and Sponge Roof](doc/levels.jpg)

These pictures were made by the program, the second one like this:

```
MarbleMarcher --replay tests/runs/level-05.replay --time 2 --headless --render level.ppm --size 800x450
```

## Build

Ubuntu or Debian:

```
sudo apt install g++ cmake libsdl2-dev libgtest-dev xvfb
```

Fedora (`gcc-c++ cmake SDL2-devel gtest-devel xorg-x11-server-Xvfb`) and Arch (`gcc cmake sdl2-compat gtest
xorg-server-xvfb`) have the same things under these names; the commands have not been tried there.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
./build/MarbleMarcher
```

`cmake --install build` installs the program, a desktop entry and an icon that the build draws. The program needs no
files next to it and runs from any folder. It needs OpenGL 3.3.

GoogleTest is needed for the tests only and `xvfb-run` for the tests with a window. Without SDL2, the program is built
without its window: replays, `--render`, `--list-levels` and `--check` still work.

## Play

Each level starts with a flight around the landscape, then a countdown. Time runs from GO until the marble touches the
flag. Finishing a level opens the next one. If the marble falls off or the moving landscape closes around it, the level
starts again. Every level has a gold, a silver and a bronze time: 1.3, 2 and 4 times the run that comes with the tests,
plus half a second.

| Input | Effect |
|---|---|
| W A S D (by the place of the keys), arrow keys | roll ahead, left, back, right, as the camera sees it |
| mouse | turn the camera around the marble, look up and down |
| mouse wheel, PageUp, PageDown | distance of the camera |
| R, right mouse button | restart the level |
| Escape, middle mouse button | pause and continue |
| Space, click | skip the flight |
| left mouse button held | faster flight |

A game controller works too: left stick rolls, right stick turns the camera, Start pauses, Y restarts, A skips and
chooses, B goes back. The keys can be changed in the settings. The settings also hold the volume of music and sounds,
the mouse speed, the direction of the mouse, full screen, the resolution of the picture (automatic, or 25 to 200 % of
the window), the display of the frame rate and "Less motion", which leaves out the camera flight and the swinging
pictures behind the menus.

After the last level, the page with the controls offers tricks (free flight, other gravity, a larger marble and more).
Runs with tricks are not saved. `--practice` opens all levels and the tricks, and saves nothing.

## Options

```
MarbleMarcher [options]

  --level N            start level N at once (it must be unlocked, or use --practice)
  --level-file FILE    play a level from a text file; no record is saved
  --practice           all levels are unlocked, nothing is saved
  --size WxH           size of the window or of the picture for --render
  --fullscreen         fill the screen
  --scale P            picture resolution in percent of the window, 25 to 200
  --mute               no sound for this run
  --data DIR           folder for records and settings
  --record FILE        write the last attempt to a replay file
  --replay FILE        watch a replay
  --headless           no window and no sound; needs --replay or --render
  --render FILE.ppm    draw one picture without a window; with --level N or --replay FILE
  --time T             moment of that picture in seconds after GO
  --list-levels        table of the levels
  --check              test all levels, or the one of --level or --level-file
  --runs DIR           for --check: folder with level-01.replay, level-02.replay ...
  --help, --version
```

Exit status: 0 normal end, 1 the program cannot go on, a check has failed or something could not be written (full
disk), 2 wrong use or an unusable input file.

```
$ ./build/MarbleMarcher --replay tests/runs/level-01.replay --headless
level 1  steps 218  time 0:03.633  goal
$ ./build/MarbleMarcher --check --runs tests/runs | tail -2
level 36  Fault Lines           ok  run 0:09.517
36 levels, 0 with problems
```

## Saved files

Records and settings are text files (`records.txt`, `settings.txt`) in `$XDG_DATA_HOME/marblemarcher/`, or else in
`~/.local/share/marblemarcher/`. A record is written at once when the flag is reached. If two games run at the same
time, the better time wins. A damaged or much too large file is kept under another name. A record belongs to one version
of a level: if the level changes, it starts empty. Its colours and materials do not count.

The run of a record can be watched from the level selection. A replay is a text file with the inputs of every step of
1/60 s; the same inputs give the same run, bit for bit, on the same kind of processor.

## Own levels

A level is a text file of `key = value` lines. This one is a flat round table:

```
name = Plain table
kind = test
symmetry = cube
rounds = 0
scale = 2
shift = 0 0 0
rounding = 0.2
core = table 0 3
radius = 0.05
start = 1 0.05 1
heading = 0
flag = 1 0 0
limit = -1
medals = 120 180 300
```

```
$ ./build/MarbleMarcher --check --level-file my.level
level  0  Plain table           ok
1 level, 0 with problems
$ ./build/MarbleMarcher --level-file my.level
```

The landscape is made by folding space again and again: in each of `rounds` rounds a point is turned (`turn`, degrees
about x, y, z), mirrored into one part of space (`symmetry` = `cube`, `sponge`, `pyramid`, `crystal` or `wheel3` to
`wheel9`, and further `mirror = x y z distance` lines), enlarged by `scale` and moved by `shift`. A rounded box
(`leaf`, `rounding`) is what is left at the end.

| Key | Meaning |
|---|---|
| `name`, `kind` | name and family; `name` is required |
| `rounds`, `scale`, `shift` | required, see above |
| `cut` | `plane HEIGHT` takes away what is higher, `ball RADIUS` what is outside |
| `core` | `table HEIGHT RADIUS` adds a round table, `ball RADIUS` a ball |
| `gravity` | `down`, or `centre` for a planet |
| `radius`, `start`, `flag`, `limit` | required: size of the marble, its centre, foot of the flag, height under which it is lost (on a planet: distance from the centre) |
| `heading` | where the camera looks at the start, in degrees |
| `medals` | gold, silver and bronze time in steps of 1/60 s |
| `swing_turn`, `swing_shift`, `swing_period` | a moving landscape: how far `turn` and `shift` swing, and the period in seconds |
| `sun_height`, `sun_heading` | where the sun stands, in degrees |
| `sun`, `zenith`, `horizon` | colours of the sun and of the sky above and at the horizon; colours are three numbers |
| `clouds` | 0 for a clear sky to 1 for a covered one |
| `stone_a`, `stone_b`, `stone_c` | colours that the rock is mixed from |
| `layers`, `cracks`, `polish` | how much of each the rock has, 0 to 1 |
| `ground`, `ground_colour` | what lies on flat places: `stone` (nothing), `sand`, `grass` or `snow`, and its colour |
| `glass`, `flag_colour` | colours of the marble and of the flag |

A wrong line is reported with its number. The files in `levels/` are the levels of the game.

`cmake -DMARBLE_TOOLS=ON` also builds two tools:

- `level_workshop search RECIPE SEED COUNT FOLDER` looks for new levels by varying shapes at random and finding a run to
  the flag; `level_workshop recipes` lists the recipes.
- `level_workshop course LEVEL MIN MAX SEED OUTNAME [easy|hard] [STARTS] [NODES]` looks for another start and flag on a
  landscape that is there already, with a run of MIN to MAX seconds that leads around something.
- `level_workshop solve LEVEL REPLAY [NODES]` looks for a run in a level.
- `write_sounds FOLDER` writes all sounds and music as WAV files.

## Sound

All sounds and the three pieces of music are calculated by the program. Without a sound device it says so and goes on.

## Tests

`ctest --test-dir build` runs the physics against shapes with exact solutions, the distance functions, marbles thrown at
every level, every level with a stored run to its flag, the courses (players that only hold a direction or only head
for the flag, lengths and detours of the runs, a difficulty that grows with the level number, the flag being visible at
the start, pictures with something to see and without noise), the materials (relief that fits its shading, detail that
fades, ground that moves with a moving landscape), replays, records (full disk, two games, killed game), menus, pictures
and sounds. The tests with a window compare the picture of the graphics card with that of the processor.
`MARBLE_THROWS=1000` throws more marbles. `-DMARBLE_SANITIZE=address,undefined` or `thread` builds with sanitizers.

## Limits

- A test that needs a folder that cannot be written is skipped when the tests run as root.
- The window is tested on a virtual display with a software renderer. Frame rates on real graphics cards, game
  controllers, full screen and the sound device have not been measured or tried by hand.
- Collisions are searched down to 0.02 of the marble radius. Of 36,000 marbles thrown at random (1000 per level), none
  got more than 0.05 of its radius into a landscape that stands still, and none more than 0.1 into one that moves.
- In a moving landscape, stone can appear where the marble is. It is pushed aside then, or the level starts again if
  there is no room left.
- The level selection shows 12 levels per page.
- Lines of level files and names in them must be printable ASCII.
