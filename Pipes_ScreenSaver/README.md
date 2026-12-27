# pipes

A screen saver for the terminal: a pipe grows over the window in straight pieces and bends. Where it leaves the
window, it comes in again at the opposite side in a slightly different colour. Start it, look at it, press `q`.
Afterwards the terminal is as it was before.

It can also repeat a picture exactly, stop after a given time, and write pictures as text. That makes it useful as
a background in recordings. The program is written in C and uses nothing but the standard library and the POSIX
functions for terminals.

```console
$ pipes --print 64x14 --seed 5 --pipes 3 --style round --cross join --frames 130
          ╰─────┼────┤│         ╰──────╮      │  │  │    │ │
           ╭────┼────┤├╮               │      │  ╰──┤    │ │
           │    │    │││               │      ├─────┼─╮  │ │
              ╭─╯    │││               │      │     │╭┤ ╭┼─┤
              │      │││       ╭───    │ ╭╮   │   ╭─┼┤│ ││╭┼─╮
              │      ╰┼╯    ╭─╮│       ╰─┼┼───┼───┼─┼┼┼╮││││ │
              ╰──────╮│     │ ││         ││   │   ╰─┤│││││││ │
                     ││     │ ││         ││   │     ├┤├┴┼┼┴┤ │
                     │├─────┼─╯│          │   │     │┼┼─┼╯ │ │
                     ││     │  │          │   │     │││ │  │ │
          ╭─────╮    ││     │  │       ───┼───┼─────┼┼┼─┼──┤ │
          │     │    ││     │  │          │   │     │╰┴─┼──┼─╯
          │     │    ││     │  ││         ╰───┤     ├───┤  │
          │     │    ││     ╰──╯│             │  ╭──┼───┴╮ │
```

## Build and install

A C11 compiler, `make` and a system with POSIX terminals are enough. Everything here was tried on Linux with
GCC 13 and Clang 18; other systems were not available.

```sh
make                       # builds out/pipes
make check                 # builds and runs the tests, about 40 seconds
sudo make install          # copies the program and its manual page to /usr/local
sudo make uninstall        # removes these two files
```

`CC`, `CFLAGS`, `LDFLAGS`, `PREFIX` and `DESTDIR` work as usual, for example
`make install PREFIX="$HOME/.local"`. The installed program does not need the source folder any more.

CMake 3.16 or newer works as well:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$HOME/.local"
```

## Options

All settings are options; nothing has to be changed in the source. `pipes` alone gives one purple pipe with heavy
lines and normal characters, one piece every 15 milliseconds, and runs until a key ends it.

| Option | Meaning | Default |
|---|---|---|
| `-p`, `--pipes N` | number of pipes that grow at the same time, 1 to 1000 | `1` |
| `-T`, `--turn P` | chance of a bend in percent, for each piece, 0 to 100, decimals allowed. More means more bends | `20` |
| `-x`, `--cross MODE` | where pipes meet: `over` = the new piece hides the old one, `join` = the lines are connected | `over` |
| `-f`, `--fill P` | begin again when this part of the window is covered, in percent, 1 to 100. `100` never begins again | `70` |
| `-w`, `--warmup N` | calculate N pictures before the first one is shown, 0 to 1000000 | `0` |
| `-S`, `--style NAME` | `heavy`, `light`, `round`, `double`, `ascii`, or `auto`: `heavy` in a locale with UTF-8, else `ascii` | `auto` |
| `-c`, `--color COLOUR` | a name (see below), six hexadecimal digits `RRGGBB`, or `random` | `magenta` |
| `-v`, `--variance N` | largest difference of the red, green and blue part of a pipe from that colour, 0 to 255 | `25` |
| `-b`, `--bold` and `-B`, `--no-bold` | bold or normal characters | normal |
| `--colors MODE` | what the terminal can show: `auto`, `24bit`, `256`, `16` or `none` | `auto` |
| `-d`, `--delay MS` | milliseconds between two pictures, 1 to 10000 | `15` |
| `-t`, `--time SECONDS` | end after this time, up to 1000000000, decimals allowed | no limit |
| `-n`, `--frames N` | end after N pictures | no limit |
| `--any-key` | every key ends the program | off |
| `-s`, `--seed N` | start of the random numbers, 0 to 18446744073709551615 | different each time |
| `--print COLUMNSxROWS` | write the last picture as text, 1x1 to 1000x1000 | off |
| `-h`, `--help`; `--version` | show the options; show the version | |

Values can be written as `--delay 80`, `--delay=80`, `-d 80` or `-d80`. If an option is repeated, the last one
counts.

```sh
pipes --pipes 5 --color random --style round   # five pipes in strong colours
pipes --cross join --turn 50                   # a carpet with many crossings
pipes --fill 100 --warmup 3000                 # begins with a busy window and never clears it
pipes --style ascii --color green --bold       # works in every locale
pipes --time 30 --seed 7                       # the same half minute every time
pipes --delay 100 --any-key                    # slow, and any key ends it
```

In each picture every pipe has grown by one piece. When the part of `--fill` is covered, the picture stays for a
second, and then all pipes begin anew at other places. If `--delay` does not fit exactly into this second, it is
as many delays as fit, but at least one. For `--frames` the full picture counts once. In a window of 80 x 24 a
single pipe needs about 37 seconds to cover 70 percent. `--warmup` has an effect only at the start of the program,
not on later beginnings. Its pictures are calculated before the screen changes. That is not noticeable with usual
numbers, but a million pictures of 1000 pipes took 25 seconds; meanwhile only a signal, also Ctrl-C, ends the program.

The colour names are `black` 191919, `red` 991919, `green` 199919, `yellow` 999919, `blue` 191999,
`magenta` 991999, `cyan` 199999 and `white` 999999. A pipe takes a new colour each time it passes an edge of the
window. With `random` this is a strong colour of any hue with the same brightness, which has a contrast of at
least 3 to 1 on black and on white. The nearest one of 256 or 16 colours can have less. `--variance` has no effect
on it.

The same pipe with the two ways to cross, in two of the styles:

```console
$ pipes --print 40x8 --frames 160 --seed 9 --cross over --style double
═══╝                   ║     ║═════╗╝═══
                       ╚═══╗ ║  ╚══║═══╝
                           ║╔╗  ║║ ║
                           ║║║╔═║╗═║
                       ╔════╚═══╗║ ║
                       ║   ║ ╚══║║ ║
                       ║   ║   ╗║║ ║╗
═══╗                   ║   ╚═╔══║║═║║  ╔
```

```console
$ pipes --print 40x8 --frames 160 --seed 9 --cross join --style light
───┘                   │     │──┼┼─┼┴──┼
                       └───┐ │  ├┼─┼───┘
                           │┌┤  ││ │
                           │││┌─┼┼─┤
                       ┌───┼┴┼┼─┤│ │
                       │   │ └┴─┤│ │
                       │   │   ┐││ ├┐
───┐                   │   └─┬─┴┼┼─┤│  ┌
```

A mistake is reported before the screen is touched:

```console
$ pipes --turn 120
pipes: --turn: 120 is too large (0 to 100)
pipes: 'pipes --help' shows all options
```

## Keys

| Key | Effect |
|---|---|
| `q`, `Q`, Escape, Ctrl-C | end |
| space, `p` | pause, go on |
| `+`, `-` | faster, slower: a fifth less or a quarter more time between the pictures |
| `c` | begin again with an empty window |
| Ctrl-Z | put the terminal back and stop; `fg` continues with the full picture |

Other keys, pasted text and mouse reports have no effect. If standard input is not a terminal, there are no keys;
the program then ends by a limit or a signal, and Ctrl-C is such a signal.

## Pictures as text

`--print` calculates pictures as if there were a window of the given size, without waiting, and writes the last one.
It neither needs a terminal nor changes one. Without `--frames` it is picture 500. There are exactly as many
lines and columns as asked for.

```console
$ pipes --print 40x6 --frames 200 --seed 7 --style ascii
         |+---------------|---|-|-|   |
         || | +---+---+---+-----+ |+--+
         || |+|         ++|---+   +|--+
         || |||         | |     +-||--+
-+       +|-----------+ | |     | ||  +-
--+      +| |     |  || | |   +-|-|+----
```

With `--colors 24bit`, `256` or `16` the text contains the control sequences for colours and bold, and `cat` shows the
picture as it is on the terminal. `--delay` and `--time` have no influence on it. `--style auto` follows the locale
here too; the other styles write UTF-8 in every locale, because the text may be meant for a file.

The same options and the same seed give the same bytes everywhere. All random numbers come from SplitMix64 (Steele,
Lea and Flood, "Fast Splittable Pseudorandom Number Generators", 2014), and no floating point numbers are
used.

## Exit status

| Status | Meaning |
|---|---|
| 0 | ended by a key or a limit; also `--help`, `--version` and `--print` |
| 1 | no terminal, not enough memory, a style that the locale cannot show, or writing failed |
| 2 | wrong command line |
| by a signal | after SIGHUP, SIGINT, SIGQUIT or SIGTERM the terminal is put back, then the program ends by the same signal |

## Environment

| Variable | Effect |
|---|---|
| `NO_COLOR` | set and not empty: no colours |
| `TERM` | `dumb` and `vt100`: no colours; a name that contains `256color`: 256 colours |
| `COLORTERM` | `truecolor` or `24bit`: every colour |
| `COLUMNS`, `LINES` | size of the window, if the terminal does not know it; without them it is 80 x 24 |
| `LC_ALL`, `LC_CTYPE`, `LANG` | encoding of characters |

The first of these that applies decides about colours: `NO_COLOR`, `TERM` without colours, `COLORTERM`, `TERM` with 256
colours. Otherwise the 16 basic colours are used. `--colors` overrides all of them. For 256 and 16 colours the nearest
one is taken; for the 16 colours the values of a VGA text screen are assumed (170 for a basic channel, 85 more for the
bright colours). The background is never changed.

## How it works

A place in the window stores which of its four sides are open, as a number from 0 to 15, and a colour. Laying a
piece means to open the side from which the pipe comes and the side to which it goes. With `--cross join` these are
added to the sides that are open already, so crossings need no rules of their own. A style is a table that has a
character for each of these numbers.

The time from an empty window to the next one is a round. Each pipe has its own random generator, which is made from
the seed, the number of the round and the number of the pipe. A new round begins when the window is full enough, when
its size changes, and with the key `c`. What it looks like depends only on its number and the size of the window, not
on how long the rounds before it were.

| Files in `src` | Task |
|---|---|
| `main`, `options`, `arguments`, `number` | command line |
| `plumbing`, `style`, `random` | the pipes, without any knowledge of terminals |
| `picture`, `colour` | a picture made of characters, and the palettes |
| `painter` | finds what is different from the picture on the screen and writes only that |
| `player`, `scene.h` | time, keys and window; shows any scene that can calculate pictures |
| `terminal`, `keys` | modes, signals, waiting, and the sequences that keys send |

One picture is one block of output, enclosed in the marks for synchronized output. Terminals that know them show it at
once. If a terminal is slow, the pictures come later, and nothing piles up in memory. In a window of 120 x 40 with the
usual settings the program sent 1.7 kB per second and used 0.2 percent of one processor core; with 1000 pipes and
`--fill 100` in a window of 300 x 90 it was 2 percent.

## Tests

`make check` and `ctest` run the same four programs:

- `unit` checks the parts alone. Among other things it follows the pipes in 240 random combinations of options with
  1000 pictures each, and draws them a second time in a simpler way: every piece has to fit to the one before it, also
  over an edge, no pipe turns back, and colours change exactly at the edges. All pairs of pieces are laid on each
  other in every style, and all places and directions are tried in small windows down to 1 x 1.
- `program` starts the finished program in a pseudo terminal, follows its output with a model of a screen, and compares
  every picture with the calculated one. It also tries every key, every way out, changes of the window, Ctrl-Z and
  `fg`, the background, slow and dead terminals, and lack of memory.
- `documents` runs the examples in this file that show an output, and looks for every option in this file and in the
  manual page.
- `install` installs a copy into an empty folder and removes it again. It also replaces an older installation, and one
  that is running.

## Known limits

- After `kill -9` nothing can be put back. `reset` repairs the terminal.
- A terminal does not tell the difference between the Escape key and the start of an arrow key. The program waits 50
  milliseconds for the rest. On a connection where a key arrives in pieces that are further apart, an arrow key can end
  the program. Another key within these 50 milliseconds counts as this key with Alt, and then Escape has no effect.
- Pasted text is ignored on terminals that mark it ("bracketed paste"). On others it looks like typed keys. Ctrl-C ends
  the program also inside of pasted text.
- Windows larger than 2000 columns or rows are used up to that size.
- On a terminal without a second screen, what was there before is lost. The screen is empty afterwards.
- A bend has the same character in all directions with `--style ascii`, and so has every crossing.
