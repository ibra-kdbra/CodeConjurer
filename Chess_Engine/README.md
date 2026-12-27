# Chess-Engine

A chess engine written in C++17. It speaks UCI, the protocol used by most chess programs, so it can be added to them as an opponent or
to analyse games. It also has its own small board, to play against it with the mouse.

The build produces:

| Program       | What it does                                                                          |
|---------------|---------------------------------------------------------------------------------------|
| `chess_uci`   | the engine, for chess programs and for the terminal                                   |
| `chess_perft` | counts the positions reachable from a given one, to check the move generator          |
| `chess_gui`   | a board to play against the engine, only if [raylib](https://www.raylib.com) is available |

# Building

Only [cmake](https://cmake.org) 3.16 or newer and GCC or Clang are needed:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
(cd build && ctest)
```

The tests use [GoogleTest](https://github.com/google/googletest), which is downloaded if it isn't installed
(`apt install libgtest-dev`). `-DBUILD_TESTING=OFF` builds without it, and then nothing is downloaded.

| Option                  | Effect                                                                                    |
|-------------------------|-------------------------------------------------------------------------------------------|
| `-DCHESS_FETCH_RAYLIB=ON` | download and compile raylib 5.5 if it isn't installed, to get `chess_gui`. On Linux it needs the X11 and OpenGL headers: `apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev` |
| `-DCHESS_BUILD_GUI=OFF` | don't even look for raylib                                                                |
| `-DCHESS_NATIVE=ON`     | use all the instructions of your CPU; the programs may not run on another one             |

`cmake --install build --prefix <directory>` copies the programs. They don't read any data file, so they can be moved and started from anywhere.

# Usage

## In a chess program

Add `build/chess_uci` as a new UCI engine, without any argument. It has these options:

| Option          | Default | Meaning                                                                |
|-----------------|---------|------------------------------------------------------------------------|
| `Hash`          | 64      | size of the transposition table, in MB; it never takes more than 3/4 of the memory available to the program |
| `Clear Hash`    |         | forget the previous searches                                           |
| `Threads`       | 1       | number of search threads                                               |
| `MultiPV`       | 1       | number of best lines to show                                           |
| `Move Overhead` | 30      | milliseconds lost at each move; increase it if the engine plays through a slow connection |
| `Ponder`        | false   | tells the engine that it may think during the opponent's turn          |

## In a terminal

```
$ build/chess_uci
position startpos moves e2e4 e7e5
go depth 8
info depth 1 seldepth 3 multipv 1 score cp 51 nodes 32 nps 32000 hashfull 0 time 0 pv d2d4 e5d4 d1d4
info depth 2 seldepth 3 multipv 1 score cp 129 nodes 83 nps 83000 hashfull 0 time 0 pv g1f3 a7a6
info depth 3 seldepth 4 multipv 1 score cp 51 nodes 225 nps 225000 hashfull 0 time 0 pv d2d4 e5d4 d1d4
info depth 4 seldepth 5 multipv 1 score cp 76 nodes 588 nps 588000 hashfull 0 time 0 pv b1c3 a7a6 d2d4 e5d4
info depth 5 seldepth 9 multipv 1 score cp 77 nodes 926 nps 926000 hashfull 0 time 1 pv b1c3 d7d6 d2d4 e5d4 d1d4
info depth 6 seldepth 9 multipv 1 score cp 39 nodes 1935 nps 1935000 hashfull 0 time 1 pv b1c3 b8c6 g1f3 a7a6 d2d4 e5d4
info depth 7 seldepth 11 multipv 1 score cp 38 nodes 3439 nps 1146333 hashfull 0 time 3 pv g1f3 d7d5 f3e5 b8c6 e5c6 b7c6 e4d5 c6d5
info depth 8 seldepth 14 multipv 1 score cp 52 nodes 6019 nps 1203800 hashfull 0 time 5 pv g1f3 g8f6 b1c3 b8c6 d2d4 d7d6 f1c4
bestmove g1f3 ponder g8f6
```

`go` understands `depth`, `nodes`, `movetime`, `wtime`, `btime`, `winc`, `binc`, `movestogo`, `mate`, `searchmoves`, `ponder`,
`infinite` and `perft`. An infinite search only ends with `stop`, even if the game is already over. The last `info` line is always
about the move that is played; with `MultiPV` above 1 it is the last one with `multipv 1`. There are also `d` (show the board),
`eval`, `bench` and `help`. A command can also be given as arguments:

```
$ build/chess_uci bench
...
Depth: 11
Nodes: 387889
Time:  260 ms
Speed: 1491880 nodes/second
```

The number of nodes only depends on the code: if it changes, the engine plays differently.

What can't be understood is reported, and the program goes on:

```
$ build/chess_uci
position startpos moves e2e5
info string error: illegal move 'e2e5' in rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1
position fen banana
info string error: invalid fen: expected 4 to 6 fields, got 1
fly
info string error: unknown command 'fly', try 'help'
```

## Counting positions

```
$ build/chess_perft 5
Nodes: 4865609
Calculated in: 0.022361s, or 22.361ms (217.593 million nodes/s)

$ build/chess_perft 4 "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
Nodes: 4085603
Calculated in: 0.0161973s, or 16.1973ms (252.24 million nodes/s)
```

`--divide` shows the count of each move. Without arguments, the position and the depth are asked on the terminal.

## Playing with the mouse

`chess_gui` accepts `--black`, `--time <milliseconds>`, `--fen <position>` and `--no-sound`. Click on a piece and on its target,
or drag it. `U` takes back a move, `N` starts a new game, `S` switches sides, `F` flips the board, `+` and `-` change the thinking time.
A dot marks the squares where the selected piece can go, a frame what it can take. The window can be resized: everything is drawn again
for the new size.

# How it works

- **Board** (`position.cpp`, `move_gen.cpp`, `bitboard.cpp`): bitboards, with magic multiplications for the sliding pieces.
  Only legal moves are generated: pins and checks are found first, instead of trying each move.
- **Search** (`search.cpp`): iterative deepening, principal variation search with aspiration windows, quiescence search with static exchange
  evaluation, null move, late move reductions, pruning and singular extensions. Moves are ordered by the hash move, the value of the
  captures, killers and history. `go mate <n>` turns off everything that could miss a mate.
- **Transposition table** (`transposition.cpp`): shared by the threads without locks.
- **Evaluation** (`evaluate.cpp`, `psqt.hpp`): material and piece-square tables, mobility, pawn structure, passed pawns, king safety, threats,
  and some knowledge about endgames, blended between middlegame and endgame. The weights were fitted to the results of
  about 19,600 games played by the engine against itself.
- **Window** (`gui_chess.cpp`): the pieces (`piece_art.cpp`) and the letters (`lettering.cpp`) are lists of curves, and each pixel is colored
  by its distance from them (`shapes.cpp`), which gives smooth edges at any size. The sounds are computed when the program starts
  (`sounds.cpp`). None of this needs raylib, which opens the window, shows the pictures and plays the sounds.
- **Rules**: castling, en passant, promotions, stalemate, 50 moves, repetition and insufficient material. `Board` (`board.hpp`)
  is the class to use to add chess to another program: it checks everything it is asked to do.

# Tests

```
$ (cd build && ctest)
...
100% tests passed, 0 tests failed out of 137
```

- Move generator: the published [perft results](https://www.chessprogramming.org/Perft_Results), and the positions of Martin
  Sedlak about a single rule, each one also with the colors swapped. `build/tests/chess_tests --extended` goes one move deeper.
- Search: mates (compared with a brute force search), draws, tactics, basic endgames, limits, `stop`.
- UCI: whole sessions, options, invalid positions, random input, and the program running in another process, also with
  less memory than it asks for.
- Pieces, letters and sounds, without a screen or a sound device: every piece is inside its square, different from the others and visible on both
  colors of the board, no text is cut off in windows from 320x360 to 2600x1500, the sounds have no clicks and aren't too loud.
- With `chess_gui` there is one more test, about what it does without a screen. Playing with the mouse has to be tried by hand.
- If Python has the `chess` package, there is one more for the script that plays the matches.

Two scripts compare the engine with other programs. They need Python and `pip install chess`. The first one checks the legal moves against
those of python-chess, the second one plays a match with a real clock:

```
$ python3 tools/compare_movegen.py build/chess_uci --positions 50000
50000 positions from 143 games, 816644 legal moves: no difference
```

```
$ python3 tools/match.py build/chess_uci /usr/games/stockfish --games 100 --tc 5+0.1 --jobs 2 \
    --option "Move Overhead=30" --opponent-option "Move Overhead=30" \
    --opponent-option UCI_LimitStrength=true --opponent-option UCI_Elo=2800
chess_uci - opponent, 100 games at 5+0.1: +30 =37 -33, 48.5%
Elo difference: -10 (95% interval: -65 to +44)
Games lost on time, by an illegal move, a crash or the lack of a move: 0 by chess_uci, 0 by the opponent
Mean time of a move: 136 ms by chess_uci, 162 ms by the opponent
Lowest clock of chess_uci: 0.07 s
```

The opponent was Stockfish 16, reduced by its own options to a nominal 2800 Elo. That number is Stockfish's estimate for its own setting, on other hardware
and at another speed: it isn't the rating of this engine. Look at the mean times too: with a `Move Overhead` near the increment or above it, Stockfish
plays almost without thinking when its clock is low, and the result says nothing.

# Limits

- No opening book, no endgame tables, no neural network, no Chess960.
- Tried with XBoard 4.9.1 (through the Polyglot adapter, two games) and with python-chess, not with other chess programs.
- Compiled and tested on Linux x86-64 with GCC 13 and Clang 18. `chess_uci` also compiles with MinGW-w64, but it wasn't run on Windows.
