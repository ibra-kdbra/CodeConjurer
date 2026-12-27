# POng

The classic table tennis game, for one player against the computer or for two players at one keyboard.

![A rally: the ball flies towards the right paddle](doc/pong.png)

Where the ball meets the paddle decides where it goes: the middle sends it back straight, the ends send it up or down
by up to 60 degrees. Every hit makes it 4 % faster. Whoever misses it gives a point to the other side, and the next
serve goes to the side that lost the point. Five points win.

## Build

The game is written in C++17 and needs CMake 3.16 or newer and SDL 2.0.10 or newer. On Ubuntu 24.04:

```sh
sudo apt install g++ make cmake libsdl2-dev libgtest-dev
cd POng
make
build/pong
```

`make` only calls CMake, so `cmake -S . -B build && cmake --build build` does the same. `libgtest-dev` is needed for
the tests; without it CMake downloads GoogleTest 1.14.0 when the tests are built. Without SDL the program is built as
well, but it has no window and can only simulate (see below).

`sudo make install` puts the program into `/usr/local/bin`, and `make install PREFIX="$HOME/.local"` into `~/.local/bin`.
`make uninstall` with the same `PREFIX` removes it. The program needs no other files: letters, picture and sounds are
calculated.

## Controls

You play on the right side.

| Started with | Up and down | Serve, go on, new game |
|---|---|---|
| `pong` or `pong mouse` | mouse | space |
| `pong keyboard` | arrow keys | space |
| `pong joystick` | left stick or cross of a controller | any other button, or space |

With `--two-players` the left paddle belongs to the keys `W` and `S`.

| Key | Effect |
|---|---|
| P | pause; the game also pauses when the window loses the focus or the controller is unplugged |
| M | sound off and on |
| F11 | full screen on and off |
| Escape | end the program |

If the controller is unplugged you can plug it in again, or go on with space and the mouse.

## Options

`pong [mouse|keyboard|joystick] [options]`

| Option | Meaning |
|---|---|
| `--two-players` | a second player instead of the computer |
| `--level easy\|normal\|hard` | strength of the computer, default normal |
| `--points N` | points to win, 1 to 99, default 5 |
| `--fullscreen` | start with the full screen |
| `--mute` | start without sound |
| `--seed N` | the same serves and the same computer player every time |
| `--list-joysticks` | number and name of every controller |
| `--joystick N` | play with this controller, default 0 |
| `--simulate FILE` | play the commands of a file, without window and sound |
| `--help`, `--version` | |

For example, a long game for two with sound switched off:

```sh
pong keyboard --two-players --points 11 --mute
```

Exit status: 0 for a normal end, 1 if there is no display, no controller or a file cannot be read, 2 for wrong use, 3
for a faulty line in a simulation file. Without a sound device the game says so and is silent.

## Simulation

`--simulate` plays a file with one command per line and prints the state of the game where the file asks for it. It is
good for trying out the rules and for tests of other programs. `-` reads standard input.

| Command | Meaning |
|---|---|
| `run SECONDS` | let the time go on, up to 3600 seconds |
| `serve` | the same as the space key: serve, or start a new game after the end |
| `right Y`, `left Y` | put the centre of a paddle to this height, 0 to 480, like the mouse; the computer gives up the left paddle until the next game |
| `pause` | begin or end a pause |
| `state` | print one line |

Empty lines and everything after `#` are ignored. The field is 640 units wide and 480 units high, with the origin in
the upper left corner. This is `rally.txt`:

```
# The first rally of a game
serve
run 0.5
state
right 200      # the paddle moves, as if the mouse were there
run 0.4
state
run 5
state
```

```console
$ pong --seed 4 --simulate rally.txt
time 0.500 ball 519.474 225.508 speed 398.949 -28.984 left 240.000 right 240.000 score 0 0 rally
time 0.900 ball 505.223 277.792 speed -338.390 241.968 left 244.500 right 200.000 score 0 0 rally
time 5.900 ball 320.000 240.000 speed 0.000 0.000 left 240.000 right 200.000 score 1 0 waiting
```

The numbers of the ball and of the paddles belong to their centres, the speed is given in units per second to the right
and down, and the score of the left side comes first. The time stands still during a pause. The line ends with
`waiting`, `rally`, `paused` or `over`.

All lines are checked first. If one is faulty nothing is played:

```console
$ printf 'serve\nrun fast\n' | pong --simulate -
standard input:2: "run" needs one number from 0 to 3600
```

## How it works

The rules advance in steps of 1/240 of a second, whatever the display does. Within a step the program calculates the
moments at which the ball reaches a wall or the front of a paddle, and goes from one contact to the next. So a fast ball
cannot jump over a paddle, and a slow computer plays the same game as a fast one. If the computer was busy, at most a
tenth of a second is caught up.

The computer player sees the ball with a delay, guesses once for each flight where it will arrive, is wrong by a random
distance, and moves with a limited speed. The levels differ in these three numbers. Against the simulated player of the
tests, who runs after the ball with the keys, they win about 1, 15 and 67 of 100 points.

| Files in `src` | Content |
|---|---|
| `field.h`, `ball.*`, `match.*` | the rules |
| `robot.*` | the computer player |
| `game.*` | title, pause and end, and what every key does |
| `scene.*`, `pixel_letters.*`, `view.*`, `tones.*` | picture and sounds as plain numbers |
| `options.*`, `simulation.*`, `main.cpp` | command line |
| `sdl_app.*` | window, controller and sound device; the only part that knows SDL |

## Tests

```sh
make check
```

The tests need no display, sound device or controller. The window is tested with the drivers of SDL that only pretend to
have a display, and with simulated controllers. One more test plays on a virtual display if `xvfb` and `xdotool` are
installed, with full screen if `openbox` is there as well; otherwise it is skipped.

## Limits

- Two players share one computer; there is no game over a network.
- With two players only the right side can use the mouse or a controller.
- The computer always plays on the left side.
- A simulation file may be 1 MB large.
- On X11 the full screen needs a window manager, as every desktop has one.
- The smallest window is 320 x 240. Below that the small texts could not be read.
