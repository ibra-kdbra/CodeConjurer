# Snake

A snake game in a window, written in C++17 with SFML. Everything it shows and plays is made in the code: there are no
pictures, fonts or sound files, so the program works from any directory.

![A game with open edges: the snake has left the field at the top and comes in again at the bottom](doc/snake.png)

## Build

Packages on Ubuntu and Debian:

| Package | For |
|---|---|
| `g++`, `cmake` (3.16 or newer) | everything |
| `libsfml-dev` (2.5 or newer) | the window and the sound |
| `libgtest-dev` | most tests |
| `xvfb`, `libx11-dev` | the test of the window |

```
cmake -S . -B ../build-snake
cmake --build ../build-snake
ctest --test-dir ../build-snake
../build-snake/snake
```

`cmake --install ../build-snake --prefix $HOME/.local` installs the program. `make build`, `make test`,
`make install` and `make clean` are short forms with the directory `build`; `BUILD=DIRECTORY` takes another one.

Without SFML the build does not stop. It leaves out the window and says so; `--simulate` and the tests of the rules are
still there. `-DSNAKE_WINDOW=OFF` asks for this, and `-DSNAKE_SOUND=OFF` leaves out only the sound.

## Play

| Key | Effect |
|---|---|
| arrow keys, `W` `A` `S` `D` | turn; choose in the menu |
| `P`, space | pause and go on |
| Escape | menu with "Continue", "Restart" and "Main menu" |
| Return, or the mouse | take the chosen entry |

The game begins with the first key, and it pauses by itself when the window loses the focus. The main menu has the
entries "New Game", "Leaderboard", "Settings" and "Exit".

**Rules.** The field is a grid. The snake begins in the middle with four cells and moves one cell per step. Food gives 10
points and one cell, and appears on any free cell with the same probability. The game ends at a wall or at the own body,
and it is won if the field is full. The cell that the end of the tail leaves in a step is already free in this step,
except when the snake grows.

**Turns** count when the key goes down. Two quick turns between two steps are both carried out, one in each step. A turn
to the opposite direction is ignored, also as the second one of two quick turns.

**Settings**

| Setting | Values |
|---|---|
| speed | slow 6, normal 10, fast 16 steps per second; rising starts at 6 and gains 0.25 with every new cell, up to 24 |
| field | small 20 x 20, normal 40 x 40, large 60 x 60 cells |
| edges | deadly, or open: the snake comes back on the other side |
| sound | on, off |

The number of steps depends only on the time, not on the display. After an interruption the game makes up for one step
at most.

## Options

| Option | Meaning |
|---|---|
| `--size WxH` | cells of the field, 5x5 to 200x200 |
| `--speed N` | steps per second, 1 to 60 |
| `--wrap` | open edges |
| `--mute` | no sound |
| `--name NAME` | name in the leaderboard; else the login name |
| `--seed N` | start of the random numbers for the food |
| `--simulate STEPS` | play without a window and print the end |
| `--help`, `--version` | |

These options count for one start and do not change the stored settings. The exit status is 0 after a normal end, 1 if
there is no display or a file cannot be written, and 2 after wrong use.

`--simulate` takes one character for each step: `u`, `d`, `l`, `r` turn the snake and a `.` goes on. Here the edges are
open, and the snake has left the field at the right side and come back on the left:

```
$ snake --size 10x6 --wrap --seed 3 --simulate rrrrrrrruu
+..........+
:..........:
:....@.....:
:....o.....:
:...oo.....:
:.*........:
:..........:
+..........+
points 0  length 4  steps 10  direction up
game running
seed 3
```

## Files

The program keeps two text files in `$XDG_DATA_HOME/snake`, or in `~/.local/share/snake` if this variable is not set:
`settings` and `leaderboard` with the ten best results. Each line of the leaderboard has points, length, settings, date
and name. Files are written completely or not at all, and under a lock, so two games can end at the same time. A damaged
file does not stop the game: it gets the addition `.damaged`, the program says so, and an empty one begins. Links in a
directory that everybody can write to are not followed.

## Inside

| File | Content |
|---|---|
| `src/rules.cpp` | the course of a game: steps, turns, food |
| `src/keeper.cpp`, `src/leaderboard.cpp`, `src/settings.cpp`, `src/safe_file.cpp` | files |
| `src/interface.cpp`, `src/drawing.cpp` | menus and game as coloured shapes, letters as strokes on a grid of 3 x 5 points |
| `src/tones.cpp` | short tones, calculated |
| `src/window_sfml.cpp` | the only part that knows SFML: draws the shapes and hands over keys and time |
| `src/window_none.cpp` | takes its place if there is no SFML |

Because the interface only produces shapes, the tests can use it without a display.

## Tests

`ctest` runs three programs in about five seconds: the rules, files, options and the interface; the command line
together with an installation; and the real window on a virtual display that the test starts itself. The last one presses
keys and clicks, reads colours of pixels back, changes the size of the window and closes it on every page. It is left
out with a message if `xvfb` is missing.

## Limits

- The drawn letters are capitals of the Latin alphabet, digits and some signs. Letters with accents are shown without
  them, and other alphabets as a frame; the files keep the whole name.
- One player, one window.
- The code compiles for Windows with MinGW-w64, there without SFML and so without a window. It was not run there.
