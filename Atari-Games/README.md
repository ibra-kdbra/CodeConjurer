# Atari-Games

Three small games that can be played and looked into:

| Directory | Program | What it is |
|---|---|---|
| [Tetris](Tetris/README.md) | `tetris` | falling blocks in the text terminal, written in C without any library |
| [Snake](Snake/README.md) | `snake` | a snake in a window, written in C++ with SFML |
| [2048_AI](2048_AI/README.md) | `ai2048` | the game 2048 with computer players, statistics and a network that learns |

## Build everything

On Ubuntu and Debian:

```
sudo apt install build-essential cmake libsfml-dev libgtest-dev xvfb libx11-dev
cmake -S . -B ../build-games
cmake --build ../build-games -j2
ctest --test-dir ../build-games
cmake --install ../build-games --prefix $HOME/.local
```

The programs are then in `../build-games/Tetris`, `../build-games/Snake` and `../build-games/2048_AI`, and after the
last command in `$HOME/.local/bin`.

Only a C and C++17 compiler and CMake 3.16 or newer are really needed. Without SFML, Snake has no window; without
GoogleTest or Xvfb, some tests are left out. The configuration says what is missing and which package has it, and
nothing is downloaded. `python3-dev` and `pybind11-dev` add the Python module of 2048_AI.

Each directory can also be built alone, Tetris with `make` and nothing but a C compiler.

## First steps

```
tetris                               # j l move, k turns, space drops, q ends
snake                                # arrow keys
ai2048 play                          # arrow keys, h for advice
ai2048 watch                         # look at the computer player
```

All three can play without a screen as well, which the tests use:

```
$ snake --size 10x6 --wrap --seed 3 --simulate rrrrrrrruu
$ tetris --seed 42 --simulate 'jjj  kll  jjjjj  ll'
$ ai2048 watch --player random --seed 1
```

## Tests

The tests of all three parts take less than a minute one after the other and need neither a display nor a terminal.
They were run on x86-64 with GCC 13 and Clang 18, with Clang also under AddressSanitizer and
UndefinedBehaviorSanitizer, and `ai2048` under ThreadSanitizer.
