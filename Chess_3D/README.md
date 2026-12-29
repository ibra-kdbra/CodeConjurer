# Chess_3D

`chess-3d` plays chess against you on a three-dimensional board that can be turned and zoomed. It knows all rules of the game, has ten
levels of strength, saves games as PGN files and also works without a display, for scripts and for playing in a terminal. Two people can
play at the same computer as well.

![Board, list of moves and buttons](doc/board.png)

Pieces, board, patterns and letters are computed by the program when it starts. It needs no data files and can be started from anywhere.

## Build

Needed are CMake 3.16, a C++17 compiler and, for the window, GLFW 3.3 and the OpenGL headers. On Ubuntu 24.04:

```
sudo apt install build-essential cmake libglfw3-dev libgl-dev
```

`xvfb` is wanted by the tests of the window. Without it they are left out.

```
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The program is then `build/chess-3d`. `cmake --install build --prefix ~/.local` installs it together with a desktop entry, an icon and a
manual page.

| Option of CMake | Meaning |
|---|---|
| `-DCHESS3D_WINDOW=OFF` | only the commands without a display; this also happens, with a message, if GLFW or OpenGL is missing |
| `-DCHESS3D_SANITIZE=address,undefined` | build with sanitizers (`thread` is possible too) |
| `-DBUILD_TESTING=OFF` | no tests |

## Play

```
chess-3d
```

The first click on a piece decides who plays what: click a white piece to play White, a black one to play Black; then the computer opens.
Click a piece and then the square it should go to, or drag it there. The squares it can reach are marked, a king in check has a red
outline, and the last move stays marked in yellow.

| Input | Effect |
|---|---|
| left button | choose the side, select, move, drag a piece, press a button of the panel |
| middle or right button, or Shift and left button | turn the view |
| wheel, `+`, `-` | zoom |
| arrow keys, Enter | select and move with the keyboard |
| `U`, Shift+`U` | take back the last move of both sides (with two players: one move), make it again |
| `R` | new game; asks first if more than 4 moves were made and the game is not over |
| `C`, `V` | view from your side, turn the board to the other side |
| `F`, `F11` | full screen on and off |
| `L`, Page Up, Page Down | list of moves on and off, scroll it |
| `S`, `O` | save the game, open a game |
| `D` | claim a draw after a threefold repetition or 50 moves without capture or pawn move, otherwise offer one (once every 10 moves) |
| `G` | resign |
| `[`, `]` | level of the computer |
| `Q` `R` `B` `N` or `1` to `4` | choose the piece when a pawn is promoted; Escape takes the pawn back |
| `H`, `F1` | help |
| Escape | close a box, drop the selection, otherwise quit after a question |

All of this works while the computer thinks. The close button of the window quits without a question. A game that was running is kept, and
the next start offers to continue it: "Yes" goes on, "No" throws it away, Escape keeps it for later.

The game ends by itself with checkmate, stalemate, a dead position, the fifth repetition of a position, or 75 moves without capture or pawn
move. After the end you can still take moves back.

### Levels

| Level | How the computer searches |
|---|---|
| 1 | one half-move ahead, with large random errors |
| 2 | one half-move ahead, with small errors |
| 3, 4 | two and three half-moves ahead, with small errors |
| 5, 6, 7 | four, five and six half-moves ahead without errors |
| 8, 9, 10 | as deep as it gets in 1, 3 and 8 seconds |

Levels 1 to 7 stop after 1 to 4 seconds at the latest. On every level captures are followed to the end, and a mate in one is always
played. The computer thinks only when it is its turn.
`--time` sets another limit for one move. The level is remembered for the next start.

### Options

```
--side white|black|random|ask   side of the player; ask: the first click decides (default)
--two-players                   two people play at the same computer
--level N                       strength of the computer from 1 to 10 (default 5, or the last one used)
--time SECONDS                  upper limit for one computer move, 0.05 to 600
--fen TEXT                      start from this position
--open FILE                     continue the last game of a PGN file
--seed N                        fix all random choices
--size WxH                      size of the window or picture, 320x240 to 16384x16384
--fullscreen                    begin in full screen
--quality low|normal|high       smooth edges, shadows and surfaces (default normal)
--no-animation                  pieces and view jump
--screenshot FILE               write one picture of the position to a .png or .ppm file and end
--verbose                       report what happens on standard error
--help, --version
```

`--quality low` is meant for computers without a graphics chip. The picture above was made with

```
chess-3d --open game.pgn --two-players --quality high --size 1000x620 --screenshot board.png
```

## Without a display

`chess-3d --headless COMMAND` uses the same rules and the same computer player. The form of the output is stable.

**`perft DEPTH [--fen TEXT] [--divide]`** counts the sequences of legal moves; `--divide` shows the number for each first move.

```
$ chess-3d --headless perft 4
197281
$ chess-3d --headless perft 1 --divide --fen '4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1'
a5a4 1
a5a6 1
a5b4 1
a5b5 1
a5b6 1
e5e6 1
6
```

**`moves [--fen TEXT]`** lists the legal moves, sorted.

```
$ chess-3d --headless moves --fen '4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1'
Ka4
Ka6
Kb4
Kb5
Kb6
e6
```

**`bestmove [--fen TEXT] [--level N] [--time S] [--depth N] [--seed N]`** lets the computer choose. The score is in pawns, seen from the
side to move, or the number of moves until mate (negative if the side to move is mated). `--depth` searches exactly that far, without a
time limit unless `--time` is given too; the same question then always gets the same answer.

```
$ chess-3d --headless bestmove --fen '6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1'
move Rd8#
coordinates d1d8
score mate 1
depth 1
nodes 20
time 0.000
$ chess-3d --headless bestmove --fen '7k/5Q2/8/8/8/8/8/K7 b - - 0 1'
move none
reason draw by stalemate
```

**`play [--fen TEXT] [--side white|black|random] [options of bestmove]`** plays in the terminal. It reads one move or word per line and
stops at the end of the input. Answers begin with `computer`, refusals with `error`, the end of the game with `result`.

```
$ echo Rd8 | chess-3d --headless play --fen '6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1'
Write a move as Nf3 or g1f3, or one of: board, moves, undo, draw, resign, save FILE, help, quit
8 . . . . . . k .
7 . . . . . p p p
6 . . . . . . . .
5 . . . . . . . .
4 . . . . . . . .
3 . . . . . . . .
2 . . . . . P P P
1 . . . R . . K .
  a b c d e f g h
your move, White
result 1-0 White wins: checkmate
```

**`check FILE`** replays every game of a PGN file.

```
$ chess-3d --headless check game.pgn
ok 1 game
$ chess-3d --headless check bad.pgn
chess-3d: bad.pgn: game 1, move 2 (White), line 2: Ke3: the move is not legal in this position
```

**`selftest`** checks rules, notation, geometry and search in less than a second. **`icon FILE`** writes the icon of the program as SVG.

```
$ chess-3d --headless selftest
rules ok
notation ok
geometry ok
search ok
```

The exit status is 0 after success, 1 if something could not be done (no display, no OpenGL 3.3, a file that cannot be read or written, an
illegal game) and 2 after a wrong option, value or position:

```
$ chess-3d --level 5x
chess-3d: option --level: '5x': expected a whole number from 1 to 10
```

## Files

| File | Content |
|---|---|
| `$XDG_CONFIG_HOME/chess-3d/settings` (else `~/.config`) | level, size of the window, whether the list of moves is shown |
| `$XDG_STATE_HOME/chess-3d/game-N.pgn` (else `~/.local/state`) | the game that was running at the end; each running copy of the program uses its own number |
| `chess-3d-DATE-N.pgn` in the current directory | a game saved with `S`; if this directory cannot be written, it goes to the one above. The window shows the complete path |

Files are written under a temporary name and renamed when they are complete. Existing games are never overwritten. A damaged settings file or
running game is reported, renamed and not used. On Windows both directories are below `%APPDATA%`.

PGN files may contain comments, glyphs, side lines, several games, unknown tags, Windows line ends and a byte order mark. Side lines and comments
are skipped; tags are kept when a game is continued and saved.

## Limits

| What | Limit |
|---|---|
| length of a game | 10 000 half-moves |
| `perft`, `--depth` | 20 and 64 |
| text of a position | 200 characters, counters up to 10 000 |
| file opened in the window | 16 MB; `check` has no limit, it reads the file piece by piece |

There are no clocks, no sounds and no opening book.

## Use in other programs

The directory `lib` is a static library without any display code: rules and notation (`rules/`), computer player (`engine/`), geometry of the view and
the shapes (`scene/`) and the course of a game (`play/`). `add_subdirectory(Chess_3D)` provides it as the target `chess3d`:

```cpp
#include <iostream>

#include "chess3d/engine/search.hpp"
#include "chess3d/rules/pgn.hpp"

int main() {
    chess::Game game;
    std::string error;
    game.play(chess::parseMove(game.position(), "e4", error));
    chess::Search search(1);  // MB of memory
    chess::Limits limits;
    limits.depth = 2;
    game.play(search.run(game.positions(), limits).move);
    std::cout << chess::writePgn(game);  // ... 1. e4 d5 *
}
```

## Tests

`ctest` runs 22 tests, 19 of them without a display. Node counts and draws are compared with known results, the search with a plain search
without shortcuts, and the thread of the computer player gets 10 000 questions with random interruptions. The tests of the window need
`xvfb-run`; they use small windows and Mesa's software renderer. `build/tests/level_match 5 3 20` lets level 5 play 20 games
against level 3; it is meant to be started by hand.

Tested on Ubuntu 24.04 with GCC 13.3 and Clang 18.1, with AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer, and with Mesa's
software renderer. The window has not been tried on a real graphics chip, and the program has not been tried on Windows or macOS.
