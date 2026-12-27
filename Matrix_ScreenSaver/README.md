# matrix

A screen saver for the terminal: lines of random characters fall down the columns, with a bright head and a
dark end. Start it, look at it, press `q`. Afterwards the terminal is as it was before.

It can also repeat a picture exactly, stop after a given time, and write pictures as text. That makes it
useful as a background in recordings. The program is written in C and uses nothing but the standard library
and the POSIX functions for terminals.

```console
$ matrix --print 64x16 --seed 2026
  m    B   L  =Z ' % o  3  )S  !8       C&8    `    Y@     9 N @
  L    >   C   X 1~> ]     :P  mc  bK   B"e `  +    /p     ! | V
  Y    a   +   l .m  r     e7  M8  LE   R { '  N    Mo     & p F
` +    k   F   O 1[  c     H{  ec  ~I   N 0 $  M     V     O S Q
Z     m`   Z   Y [L  ,     \1  h!  511  3 v K  3     "     ^   `
q     T    ~   x F0  \     sh  Tm  'Io  d - n  w     /Qv   {   u
_     U    ]   9 Ot  H     'a e5, {1\;A % / >  o     l5ok      C
7     M    \   * Uk  x     DIgE:O $pG?5   F q  )     -GP'      &
s     @    &     9V        9(#\tX oX]\J     }  9     _30?      p
!     > #  (     f%        eMaFug !YpVe     t  =     5Mdq      X
U     < e  )     7M      9 k>TNI  F{.rZ     J  %     _sj-
V     A G  d     e1      G ?-"vH oa}Rq+     x  %     oSX|
N     { >  I     _C      m 0}Vn! zID&       7  v      0_D
V     < 7  =     J!      } R#{4t a '4      T/V )      GK
M     Q d  ;     cX c  sNB ik23R 8 g-      =;b r   %  g\
"     \ %  .     48 s  >Sy VV[Hx a iC      n-@h    P  4S
```

## Build and install

A C11 compiler, `make` and a system with POSIX terminals are enough. Everything here was tried on Linux with
GCC 13 and Clang 18; other systems were not available.

```sh
make                       # builds out/matrix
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

All settings are options; nothing has to be changed in the source. `matrix` alone gives green, bold characters,
20 pictures per second, and runs until a key ends it.

| Option | Meaning | Default |
|---|---|---|
| `-l`, `--length MIN-MAX` or `--length N` | length of the lines, 1 to 1000. Both limits are included, and every length between them is equally likely | `5-25` |
| `-g`, `--gap N` | least number of free rows between two lines of one column, 0 to 1000 | `10` |
| `-r`, `--rate P` | chance in percent, per picture, that a free column starts a line, 0.1 to 100 | `7` |
| `-C`, `--chars SET` | `ascii`, `digits`, `binary`, `katakana`, or `=` followed by your own characters | `ascii` |
| `-c`, `--color COLOUR` | a name (see below) or six hexadecimal digits `RRGGBB` | `green` |
| `-v`, `--variance N` | largest difference of the red, green and blue part of a line from that colour, 0 to 255 | `25` |
| `-b`, `--bold` and `-B`, `--no-bold` | bold or normal characters | bold |
| `--colors MODE` | what the terminal can show: `auto`, `24bit`, `256`, `16` or `none` | `auto` |
| `-d`, `--delay MS` | milliseconds between two pictures, 1 to 10000 | `50` |
| `-t`, `--time SECONDS` | end after this time, up to 1000000000, decimals allowed | no limit |
| `-n`, `--frames N` | end after N pictures | no limit |
| `--any-key` | every key ends the program | off |
| `-s`, `--seed N` | start of the random numbers, 0 to 18446744073709551615 | different each time |
| `--print COLUMNSxROWS` | write the last picture as text, 1x1 to 1000x1000 | off |
| `-h`, `--help`; `--version` | show the options; show the version | |

Values can be written as `--delay 80`, `--delay=80`, `-d 80` or `-d80`. If an option is repeated, the last one
counts. The gap is the free space between the end of one line and the head of the next, not the distance
between two heads.

```sh
matrix --color cyan --chars binary          # zeros and ones
matrix --chars katakana                     # needs a locale with UTF-8
matrix --chars '=<>+-*' --no-bold           # your own characters
matrix --length 3-8 --gap 2 --rate 40       # dense rain of short lines
matrix --time 30 --seed 7                   # the same half minute every time
matrix --delay 100 --any-key                # slow, and any key ends it
```

Own characters have to be visible and one column wide. One that is given twice comes twice as often.

The colour names are `black` 191919, `red` 991919, `green` 199919, `yellow` 999919, `blue` 191999,
`magenta` 991999, `cyan` 199999 and `white` 999999.

A mistake is reported before the screen is touched:

```console
$ matrix --length 30-10
matrix: --length: 30-10 is not a range (MIN-MAX or one number, smallest first, 1 to 1000)
matrix: 'matrix --help' shows all options
```

## Keys

| Key | Effect |
|---|---|
| `q`, `Q`, Escape, Ctrl-C | end |
| space, `p` | pause, go on |
| `+`, `-` | faster, slower: a fifth less or a quarter more time between the pictures |
| Ctrl-Z | put the terminal back and stop; `fg` continues with the full picture |

Other keys, pasted text and mouse reports have no effect. If standard input is not a terminal, there are no keys;
the program then ends by a limit or a signal, and Ctrl-C is such a signal.

## Pictures as text

`--print` calculates pictures as if there were a window of the given size, without waiting, and writes the last one.
It neither needs a terminal nor changes one. Without `--frames` it is picture 100. There are exactly as many
lines and columns as asked for.

```console
$ matrix --print 40x5 --frames 60 --seed 7 --chars digits
3    1 7   86      0   22   8301  02 92
4    2 8   94      14  13   6771  70 73
7           4      41  33   47590 66 13
9           6      19  54   0 941 03 71
4           0      03  38   1 683 28 59
```

With `--colors 24bit`, `256` or `16` the text contains the control sequences for colours and bold, and `cat` shows the
picture as it is on the terminal. `--delay` and `--time` have no influence on it.

The same options and the same seed give the same bytes everywhere. All random numbers come from SplitMix64 (Steele,
Lea and Flood, "Fast Splittable Pseudorandom Number Generators", 2014), and no floating point numbers are
used.

## Exit status

| Status | Meaning |
|---|---|
| 0 | ended by a key or a limit; also `--help`, `--version` and `--print` |
| 1 | no terminal, not enough memory, a character set that the locale does not have, or writing failed |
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

Each column has its own random generator and does not know the size of the window. The rain is therefore the same in every
window with the same seed; the window shows its upper left corner. A line stores only when it started, how long it
is, its colours and the start of its random characters. The character of a row is calculated from that whenever it is
needed. When the window becomes smaller and larger again, the rain is where it would have been anyway. Columns that are
new begin at that moment.

| Files in `src` | Task |
|---|---|
| `main`, `options`, `arguments`, `number` | command line |
| `rain`, `characters`, `random` | the rain, without any knowledge of terminals |
| `picture`, `colour` | a picture made of characters, and the palettes |
| `painter` | finds what is different from the picture on the screen and writes only that |
| `player`, `scene.h` | time, keys and window; shows any scene that can calculate pictures |
| `terminal`, `keys` | modes, signals, waiting, and the sequences that keys send |

One picture is one block of output, enclosed in the marks for synchronized output. Terminals that know them show it at
once. If a terminal is slow, the pictures come later, and nothing piles up in memory. In a window of 200 x 50 with the
usual settings the program sent about 260 kB per second and used 0.5 percent of one processor core.

## Tests

`make check` and `ctest` run the same four programs:

- `unit` checks the parts alone. The rules of the rain are checked on the pictures themselves, for 240 random
  combinations of options with 300 pictures each: no line touches another one, the gap is kept, characters stay while
  they are visible, and nothing is left behind.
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
