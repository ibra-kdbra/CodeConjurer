# Tetris

The game of falling blocks for the text terminal, written in C11. It needs nothing but the standard library of a
POSIX system: no curses and no terminal database.

```
                           |          IIIIIIII  |    Next
  T E T R I S              |                    |
                           |                    |        LL
                           |                    |    LLLLLL
  Points            110    |                    |
  Best              110    |                    |    ZZZZ
                           |                    |      ZZZZ
  Level               1    |                    |
  Rows                0    |                    |      TT
                           |                    |    TTTTTT
                           |                    |
  Hold                     |                    |
                           |                    |    j a left   move left
  -                        |                    |    l d right  move right
                           |                    |    k z        turn left
                           |                    |    x up       turn right
                           |  SSSS              |    s down     one row down
                           |SSSS      ::::::::  |    space      drop
                           |JJ          OOOO    |    c          hold
                           |JJJJJJ      OOOO    |    p          pause
                           +--------------------+    q          end
                                                     ?          help
```

This is the picture with `--ascii`. Usually the pieces are blocks in seven colours.

## Build

A C compiler and `make` are enough. On Ubuntu and Debian both are in the package `build-essential`.

```
make                               # writes to the directory out/
make check                         # builds and runs the tests
sudo make install                  # /usr/local/bin/tetris and the manual page
make install PREFIX=$HOME/.local   # without administrator
make uninstall PREFIX=$HOME/.local
```

`DESTDIR`, `BINDIR`, `MANDIR`, `CC` and `CFLAGS` work as usual, and `OUT=DIRECTORY` builds somewhere else. With CMake
(3.16 or newer):

```
cmake -S . -B ../build-tetris
cmake --build ../build-tetris
ctest --test-dir ../build-tetris
```

## Keys

| Key | Effect |
|---|---|
| `j`, `a`, arrow left | one column to the left |
| `l`, `d`, arrow right | one column to the right |
| `k`, `z` | quarter turn counter-clockwise |
| `x`, arrow up | quarter turn clockwise |
| `s`, arrow down | one row down |
| space | drop to the lowest place; a second time settles the piece at once |
| `c` | hold: put the piece aside, or exchange it, once for each piece |
| `p` | pause and go on; the board is hidden |
| `?`, `h` | help; the game waits |
| `q`, Ctrl-C | end |

`--keys` replaces the six keys for left, turn, right, drop, pause and end. The usual string is `jkl pq`; for example
`--keys "hjk pq"` moves everything one key to the left. Another length or a key twice is an error.

Ctrl-Z works too: the terminal is as before, and after `fg` the game is paused. The picture needs 80 columns and 24
rows. In a smaller terminal there is a compact picture for 36 columns and 21 rows, and below that the game waits until
the window is large enough.

## Rules

The board has ten columns and twenty rows, and some hidden rows above them. Every group of seven pieces contains each of
the seven pieces once, in random order.

**Turning.** If a turned piece does not fit in its place, these places are tried in this order: one column to the left,
one to the right, for the I piece two to the left and two to the right, and at last one row up. If none is free, the
piece does not turn.

**On the ground.** A piece that lies on something can still be moved and turned for half a second. Every successful move
starts this time again, but at most 15 times for each piece. This is also the case after a drop, so a dropped piece can
slide under another one.

**Rows.** A completed row is shown for 0.2 seconds. A key in this time is not lost: it ends the waiting and applies to
the next piece.

**Points** at level *n*: 100 *n*, 300 *n*, 500 *n* and 800 *n* for one to four rows at once, 1 for each row of a soft
drop, 2 for each row of a drop. A drop over 12 rows that completes two rows at level 1 gives 24 + 300 = 324 points.

**Speed.** After every ten rows the level goes up by one. The time for one row depends only on the level. It is 30 ms
plus a part of 770 ms that loses 18.7 % with every level:

| Level | 1 | 2 | 3 | 5 | 7 | 10 | 15 | 20 |
|---|---|---|---|---|---|---|---|---|
| Seconds per row | 0.800 | 0.656 | 0.539 | 0.366 | 0.252 | 0.149 | 0.072 | 0.045 |

The game is over when there is no room for the next piece.

## Options

| Option | Meaning |
|---|---|
| `--level N` | first level, 1 to 20 |
| `--seed N` | the same number gives the same order of pieces on every computer |
| `--keys STRING` | other keys, see above |
| `--ascii` | letters instead of colours; also chosen if `NO_COLOR` is set and not empty, or if `TERM` is empty or `dumb` |
| `--name NAME` | name in the list of results; else `LOGNAME`, `USER` or `anonymous` |
| `--scores FILE` | use this list of results |
| `--no-scores` | neither read nor write a list |
| `--show-scores` | print the list and end |
| `--import-scores FILE` | add the results of another list and print the list |
| `--simulate KEYS` | play without a terminal and print the board |
| `--help`, `--version` | |

The exit status is 0 at a normal end, 1 if a result could not be stored or read, and 2 after wrong use or without a
terminal.

`--simulate` plays the given keys. A `.` lets time pass until something happens by itself, usually the fall by one row.

```
$ tetris --seed 42 --simulate 'jjj  kll  jjjjj  ll'
|.....IIII.|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|..........|
|.SS.......|
|SS...::::.|
|J.....OO..|
|JJJ...OO..|
+----------+
points 110  rows 0  level 1  game running
hold -  next L Z T  seed 42
```

## List of results

The ten best results are in `$XDG_DATA_HOME/tetris/scores`, or in `~/.local/share/tetris/scores` if this variable is not
set. After a game the result stays on the screen:

```
Game ended.
Noah: 76 points, 0 rows, level 1. Rank 2 of the best 10.

  Rank      Points   Rows  Level  Date        Name
     1         144      0      1  2026-12-27  Mia
>    2          76      0      1  2026-12-27  Noah  <- new
```

The file is a text with the heading `tetris results 1` and one line for each result: points, rows, level, date and name
with tabs between them. Names have at most 32 characters. A new list is written to a new file in the same directory,
which then takes the place of the old one, under a lock (`scores.lock`), so several games can end at the same time.
If the list cannot be written, the result is shown all the same, with the reason. Lines that make no sense are skipped
with a message.

**A common list** for several users of a computer: create a directory in which all of them, or their group, can write,
and use `--scores` with a file in it. The program gives its files there the same rights and the same group as the
directory. The directory must not have the sticky bit (as `/tmp` has it), because then only the owner of the list could
replace it. The program does not follow links in a directory that everybody can write to, neither to the file nor to a
directory on the way to it.

**Lists with four columns** (result, points, level, name), as in `/var/games/tetris.scores`, can be read as well. Their
points are counted by other rules: the first number is points times level. They cannot be compared with the results
above, so they get their own part of the list and never take a place from the others.

```
$ cat old
1200 600 2 Ann
300 300 1 Bob
$ tetris --import-scores old --scores scores
  Rank      Points   Rows  Level  Date        Name
     1         144      0      1  2026-12-27  Mia
     2          76      0      1  2026-12-27  Noah

Results from a list with four columns, which are counted in another way:
  Rank      Result      Points  Level  Name
     1        1200         600      2  Ann
     2         300         300      1  Bob
```

`--show-scores --scores FILE` shows such a list without changing anything.

## Inside

| File | Content |
|---|---|
| `src/rules.c` | the game: board, pieces, time; no input or output |
| `src/keys.c` | bytes of the keyboard, also arrow keys in pieces, to keys |
| `src/picture.c`, `src/screen.c` | a grid of characters, and the control sequences for the cells that have changed |
| `src/terminal.c` | settings of the terminal, signals, waiting |
| `src/results.c` | the list of results |
| `src/play.c`, `src/options.c`, `src/main.c` | the program |

Signals are blocked except while the program waits for a key, so none is lost, and the terminal gets its old settings
back after `q`, Ctrl-C, SIGTERM, SIGHUP, the end of the game and even after a crash; only SIGKILL leaves no chance.
Every change of the screen is sent as a difference to the picture before. A game that nobody touched for 20 seconds used
about 3 milliseconds of processor time and sent 2333 bytes to the terminal, the first picture included.

## Tests

`make check` or `ctest` run seven programs in about eight seconds. They need no terminal, because they make their own
pseudo terminal, and play with the real program in it: every key, arrow keys in single bytes, a key while a row
disappears, Ctrl-C in the pause, signals, Ctrl-Z and `fg`, other window sizes, the end of the input. The list of results
is tested on a full device, in a directory without rights, with links, damaged lines, very long names, two users (only
as root) and twenty programs that write at the same time. The last test installs into an empty directory and runs the
installed program from another one.

## Limits

- It works on systems with POSIX terminals such as Linux. There is no version for Windows.
- The terminal must understand the usual ANSI control sequences; the coloured picture uses the eight basic colours.
- Lists of results on network drives need a file system with working locks.
