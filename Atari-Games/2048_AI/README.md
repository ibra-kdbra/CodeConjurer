# 2048_AI

The game 2048 in the terminal, computer players for it, a way to compare them, and a small network that learns the game.
Everything is one program, `ai2048`, written in C++17 without other libraries. There is also a Python module, and a
script that lets a player play on a web page.

## Build

```
cmake -S . -B ../build-2048
cmake --build ../build-2048
ctest --test-dir ../build-2048
cmake --install ../build-2048 --prefix $HOME/.local
```

Packages on Ubuntu and Debian:

| Package | For |
|---|---|
| `g++`, `cmake` (3.16 or newer) | everything |
| `libgtest-dev` | most tests |
| `python3-dev`, `pybind11-dev` (2.11 or newer) | the Python module; without them it is left out with a message |

## Commands

| Command | Result |
|---|---|
| `ai2048 play` | play yourself, with advice from a computer player |
| `ai2048 watch` | look at a computer player |
| `ai2048 move BOARD` | the best move for a board |
| `ai2048 evaluate --player P ...` | many games, with statistics |
| `ai2048 collate FILE...` | one table from several files of results |
| `ai2048 replay RECORD` | check a recorded game and show its end |
| `ai2048 bench` | speed |
| `ai2048 train --out FILE` | let a network learn |
| `ai2048 model info FILE` | what is in a file with a network |
| `ai2048 list` | all players, parameters and ratings |

`ai2048 help COMMAND` shows the options. The exit status is 0 for success, 1 if a file cannot be read or written, 2 for
wrong use, 3 for invalid data (record, model, table, finished board) and 130 after Ctrl-C. A second Ctrl-C ends the
program at once.

### Play

The screen after 19 moves that follow the advice, and once more the key `h`:

```
$ ai2048 play --seed 7
100 points, 19 moves
+------+------+------+------+
|      |      |      |    2 |
+------+------+------+------+
|      |      |      |    4 |
+------+------+------+------+
|      |      |    2 |    4 |
+------+------+------+------+
|      |      |   16 |   16 |
+------+------+------+------+
arrows or w a s d move  h advice  u back  n new game  q end
monotonicity-expmx(p=0.01) would move right
```

| Key | Effect |
|---|---|
| arrow keys, `w` `a` `s` `d` | move the tiles |
| `h` | advice of the player given with `--player` |
| `u` | take the last move back, as often as you like |
| `n` | new game |
| `q`, Ctrl-C | end |

`ai2048 watch --player random --delay 50` shows a player with 50 milliseconds between the moves. The window needs 80
columns and 12 rows; a narrower one, from 29 columns on, needs some rows more for the longer lines.

### Boards and moves

A board is a number with 16 hexadecimal digits, one for each cell from the upper left one, row by row: 0 for a free
cell, else the power of two, so 1 is a tile 2 and `f` is 32768. Sixteen tile values with commas are possible, too.

```
$ ai2048 move 0x1200000000000030 --explain
right

      2      4      -      -
      -      -      -      -
      -      -      -      -
      -      -      8      -

monotonicity-expmx(p=0.01)
  left           12791.47
  up             12841.06
  right          12985.55  best
  down           12841.06
$ ai2048 move 2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0 --player expectimax:depth=3,rating=corner
right
```

A tile 65536 does not fit into a board. **Two tiles 32768 therefore never merge**; this is the same in all parts.

### Evaluate and collate

```
$ ai2048 evaluate --player random --player expectimax:depth=2,rating=corner --games 200 --csv first.csv
seed 1, 200 games for each player, 4 threads

random
  games   200 in 0.00 s, 0.108 microseconds per move
  score   mean 1099, standard error 36, median 1060
  moves   mean 119, median 117
  tile    games   share   95 % interval
  32        200  100.0 %   98.1 to 100.0 %
  64        186   93.0 %    88.6 to 95.8 %
  128       119   59.5 %    52.6 to 66.1 %
  256        14    7.0 %     4.2 to 11.4 %

corner-expmx(d=2)
  games   200 in 0.46 s, 8.448 microseconds per move
  score   mean 19131, standard error 623, median 16364
  moves   mean 1061, median 970
  tile    games   share   95 % interval
  256       200  100.0 %   98.1 to 100.0 %
  512       198   99.0 %    96.4 to 99.7 %
  1024      167   83.5 %    77.7 to 88.0 %
  2048       77   38.5 %    32.0 to 45.4 %
```

A tile counts for every game that reached it or a larger one. Every game gets its own random numbers from the seed and
its number, so the same `--seed` gives the same games for any number of `--threads` and on every processor. Ctrl-C ends
early: the finished games are counted, and the name in the table gets an addition such as `(incomplete: 37 of 100)`.
`--records FILE` writes down all moves, into another file than `--csv`. Files are written completely or not at all; one
that is already there is only replaced with `--force`, or extended with `--append`, if it is a table with the same
heading or a file with nothing but valid records.

`collate` changes counts to percentages and totals to averages:

```
$ ai2048 evaluate --player minimax:depth=2,rating=corner --games 200 --csv second.csv > /dev/null
$ ai2048 collate first.csv second.csv
player,games,seconds,thread_seconds,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768,65536,average_score,median_score,average_moves,median_moves
random,200,0.004,0.003,100,100,100,93,59.5,7,0,0,0,0,0,0,0,0,1098.7,1060,118.535,117
corner-expmx(d=2),200,0.457,1.792,100,100,100,100,100,100,99,83.5,38.5,0,0,0,0,0,19131.14,16364,1060.525,970
corner-mnmx(d=2),200,0.395,1.545,100,100,100,100,100,98.5,93.5,72,19.5,0,0,0,0,0,14896.12,14482,861.845,848.5
```

It reports missing columns, cells that are no numbers and players that are there twice.

### Records

A record is one word: two new tiles, then a move (`l`, `u`, `r`, `d`) and a new tile in turn, and the last move. A new
tile is the letter of its cell, from `a` (lower right) to `p` (upper left), small for a 2 and capital for a 4. The tile
that comes after the last move is not in the record, so the board at the end of `replay` still has a free cell.

```
$ ai2048 replay pol
      4      -      -      -
      -      -      -      -
      -      -      -      -
      -      -      -      -
0x2000000000000000
4 points, 1 move
```

`ai2048 replay --file FILE` checks every line of a file that `evaluate --records` has written.

## Players

| Text | Idea |
|---|---|
| `ordered` | the first possible move of left, up, right, down |
| `rotating` | up, right, down, left in turn |
| `random` | any possible move |
| `spamcorner` | left or up at random, right or down only if needed |
| `montecarlo:trials=100` | plays random games after each move and takes the best average |
| `randomtrials:depth=3,trials=5,rating=R` | looks ahead with some random new tiles |
| `minimax:depth=3,rating=R` | expects the worst new tile, with alpha-beta pruning |
| `expectimax:depth=3,rating=R` | the average over all new tiles |
| `expectimax:p=0.01,rating=R` | the same, but positions less likely than `p` are not looked at further |
| `model:FILE` | a network that was trained with `train` |

The names in the tables, such as `corner-expmx(d=2)`, `score-rnd_t(d=3 t=5)`, `merge-mnmx(d=-1)` and
`monte_carlo (t=500)`, are accepted as well. Depths go from 1 to 8 moves. For minimax and expectimax, a depth of 0 lets
the program choose: two moves with 8 or more free cells, three with 4 or more, else four, and one more if there are at
least nine different tiles and less than six free cells. A depth of -1 looks one move further than that. With `p`, the
search ends after eight moves at the latest. `trials` goes from 1 to 1000000.

`play`, `watch` and `move` use `expectimax:p=0.01,rating=monotonicity` if nothing else is given.

Expectimax remembers positions that it has already calculated. This memory grows with the depth, up to 64 MB for each
player and thread; the parameter `memory` changes the limit.

## Ratings

A rating says how good a position looks, for the players that look ahead. It is calculated for all eight turned and
mirrored views of the board, and the best one counts.

| No. | Name | Prefers |
|---|---|---|
| 0 | `score` | the points that it took to make the tiles |
| 1 | `merge` | free cells and equal neighbours |
| 2 | `corner` | large tiles near one corner; each step away halves the weight |
| 3 | `wall_gap` | a falling order to and fro in three columns; the fourth stays free |
| 4 | `full_wall` | a falling order to and fro through all cells, beginning along a wall |
| 5 | `strict_wall` | the same, but the first tile out of order does not count |
| 6 | `skewed_corner` | like corner, but the weights fall faster to one side than to the other |
| 7 | `monotonicity` | rows and columns that only rise or only fall, and free cells |

A finished position is worth its rating less 1000000, in all players. Values of different ratings cannot be compared
with each other. Results measured with other weights in the ratings cannot be compared with the ones below either, even
if the player has the same name.

## Results

Measured on 2026-12-27 on an Intel Xeon with 2.1 GHz, one thread, seed 1. Other programs were running on the computer
at the same time, so the times are upper limits. The columns with numbers of tiles are percentages of the games.

| Player | Games | Mean score | 512 | 2048 | 4096 | 8192 | 16384 | ms per move |
|---|---|---|---|---|---|---|---|---|
| `random` | 4000 | 1100 | 0 | 0 | 0 | 0 | 0 | 0.00004 |
| `spam_corner` | 4000 | 2227 | 4.6 | 0 | 0 | 0 | 0 | 0.00004 |
| `ordered` | 4000 | 2299 | 2.5 | 0 | 0 | 0 | 0 | 0.00003 |
| `rotating` | 4000 | 2315 | 5.9 | 0 | 0 | 0 | 0 | 0.00003 |
| `score-expmx(d=3)` | 100 | 17267 | 99 | 30 | 0 | 0 | 0 | 0.08 |
| `merge-expmx(d=3)` | 100 | 24941 | 100 | 58 | 1 | 0 | 0 | 0.09 |
| `corner-expmx(d=3)` | 100 | 53138 | 100 | 91 | 59 | 2 | 0 | 0.05 |
| `wall_gap-expmx(d=3)` | 100 | 48283 | 100 | 92 | 44 | 1 | 0 | 0.08 |
| `full_wall-expmx(d=3)` | 100 | 75706 | 100 | 97 | 80 | 19 | 0 | 0.09 |
| `strict_wall-expmx(d=3)` | 100 | 41390 | 100 | 90 | 31 | 1 | 0 | 0.23 |
| `skewed_corner-expmx(d=3)` | 100 | 65142 | 100 | 97 | 72 | 8 | 0 | 0.06 |
| `monotonicity-expmx(d=3)` | 100 | 73598 | 100 | 96 | 69 | 19 | 0 | 0.06 |
| `monte_carlo (t=100)` | 100 | 36559 | 100 | 86 | 22 | 0 | 0 | 0.42 |
| `monotonicity-rnd_t(d=3 t=5)` | 100 | 36132 | 100 | 76 | 26 | 0 | 0 | 0.03 |
| `monotonicity-mnmx(d=3)` | 100 | 38571 | 100 | 79 | 28 | 0 | 0 | 0.03 |
| `monotonicity-expmx(d=0)` | 100 | 134259 | 100 | 98 | 96 | 64 | 9 | 1.3 |
| **`monotonicity-expmx(p=0.01)`** | 100 | 170346 | 100 | 100 | 98 | 81 | 19 | 1.0 |

The last line is the usual player of `play`, `watch` and `move`. With 100 games the shares have intervals of up to 10
points to both sides. The numbers are in `results/` and come from these commands (in a shell that knows braces):

```
ai2048 evaluate --games 4000 --threads 1 --csv results/simple.csv --player={ordered,rotating,random,spamcorner}
ai2048 evaluate --threads 1 --csv results/depth-3.csv \
    --player=expectimax:depth=3,rating={score,merge,corner,wall_gap,full_wall,strict_wall,skewed_corner,monotonicity}
ai2048 evaluate --threads 1 --csv results/look-ahead.csv --player montecarlo:trials=100 \
    --player randomtrials:depth=3,trials=5 --player minimax:depth=3 --player expectimax:p=0.01 --player expectimax
```

`bench` on the same computer:

```
$ ai2048 bench
rules, random games: 23.2 million moves per second

milliseconds per move, 300 positions
      0.0001  corner-expmx(d=1)
      0.0018  corner-expmx(d=2)
      0.0702  corner-expmx(d=3)
      0.0269  corner-mnmx(d=3)
      0.3702  monte_carlo (t=100)
      0.4382  monotonicity-expmx(p=0.01)
```

## Learning

`ai2048 train` lets a network learn from its own games. The network has some groups of cells (tuples) and one number for
every combination of tiles in a group. The value of a position is the sum of these numbers over all groups in all eight
views of the board. It stands for the points that are still to come: after each move, the value of the position before
is corrected by a part (`--rate`, up to 1) of the difference to what the next move promises. This is known as TD(0)
learning on positions after the move. Each group has its own numbers, and the views share them.

```
$ ai2048 train --out default.model
tuples ponlkg,pokjie,ponljf,ponkhg,pokgfc, 12 tile values, 14929920 weights, 57.0 MB
seed 1, rate 0.25

     games  mean score    2048    4096  games per second
      1500       10109   2.3 %   0.0 %             289.8
      3000       15889  13.6 %   0.0 %             269.5
      4500       20238  31.1 %   0.8 %             124.8
...
     28500       46792  82.3 %  42.2 %              54.3
     30000       47083  82.3 %  44.2 %              49.4

written to default.model
$ ai2048 evaluate --player model:default.model --games 1000 --threads 2
seed 1, 1000 games for each player, 2 threads

model:default.model
  games   1000 in 18 s, 0.016 ms per move
  score   mean 45771, standard error 779, median 41400
  moves   mean 2213, median 2104.5
  tile    games   share   95 % interval
  128      1000  100.0 %   99.6 to 100.0 %
  256       999   99.9 %   99.4 to 100.0 %
  512       989   98.9 %    98.0 to 99.4 %
  1024      928   92.8 %    91.0 to 94.2 %
  2048      807   80.7 %    78.1 to 83.0 %
  4096      427   42.7 %    39.7 to 45.8 %
  8192       12    1.2 %      0.7 to 2.1 %
```

This took about two minutes of processor time, on a computer that was busy with other things. The player only compares
the four moves with each other and does not look further ahead, so it needs some microseconds for a move, and the usual
player about a millisecond.

The five groups were found by short training runs with many connected groups of six cells: one after the other, the
group was added that raised the points the most. Other groups may learn better in long runs.

- `--tuples` takes the letters of the cells as in records, for example `--tuples ponlkg,pokjie`.
- `--values N` (2 to 16): tiles from 2^(N-1) on count as the same.
- `--resume FILE` goes on with a model. Give another `--seed` than before, otherwise the same new tiles come again.
- `--save-every N` writes the file now and then; Ctrl-C ends early and writes it as well.
- `--memory MB`: the needed memory is calculated first. The limit is 64 MB; a larger network needs this option, and
  `model:FILE,memory=600` as a player.

**Files of models** are binary, little endian: the text `qp2048TD0`; one byte each for the number of tuples *m*, the
cells per tuple *n* and the number of tile values *c*; *m n* bytes with the cells as bit positions in a board (0 for the
lower right cell, 4 for the next one to the left, up to 60); a field of *m c^n* bits, the lowest bit of a byte first,
that marks the weights that are not 0; and these weights as 32-bit floating point numbers. The place of a weight in its
tuple is a number with the base *c*, in which the first cell is the lowest digit. If the number of marks and of weights
differ, the file is refused. Everything is checked before memory is taken for it.

## Python

If the packages are installed, CMake builds the module `players` in the build directory. `pip install .` works, too,
with GCC and with Clang; it fetches pybind11 by itself.

```python
>>> import players
>>> player = players.ExpectimaxDepthStrategy(3, 2)
>>> player.name
'corner-expmx(d=3)'
>>> player.pick_move(0x1200000000000030)
2
>>> print(player.pick_move(0x1212212112122121))
None
```

Moves are 0 left, 1 up, 2 right, 3 down, and `None` stands for a finished board. The classes are `OrderedPlayer()`,
`RandomPlayer()`, `RotatingPlayer()`, `SpamCornerPlayer()`, `MonteCarloPlayer(trials)`,
`RandomTrialsStrategy(depth, trials, heuristic)`, `MinimaxStrategy(depth, heuristic)`,
`ExpectimaxDepthStrategy(depth, heuristic)` and `ExpectimaxProbabilityStrategy(probability, heuristic)`; `heuristic` is
the number of a rating. `from_text("expectimax:p=0.01")` takes the texts of the program. Wrong values raise
`ValueError`. Other threads of Python go on while a player calculates; Ctrl-C works between two moves.

### On a web page

`python/ai2048_browser.py` plays on a page that shows the game in the usual way, with elements of the class `tile-VALUE`
and `tile-position-COLUMN-ROW`. It needs `selenium` (`pip install '.[browser]'` installs everything together with the
command `ai2048-browser`) and Chrome or Firefox. It opens only the given address and sends only arrow keys to it; after
the tile 2048 it presses the button of the page to go on. If the page has another structure, it says what is missing and
ends with status 3; if the browser does not start or cannot open the address, the status is 1.
`python/make_test_page.py` writes a page to try it:

```
$ python3 python/make_test_page.py 2048.html 7
$ ai2048-browser file://$PWD/2048.html --moves 300 --headless
monotonicity-expmx(p=0.01): 300 moves, largest tile 512, score 4544
```

Chrome refuses to start for the administrator, for example in a container, unless `--browser-option=--no-sandbox` is
added.

## Inside

| File | Content |
|---|---|
| `src/board.cpp` | the rules; a table with 65536 rows moves a board in a fraction of a microsecond |
| `src/rating.cpp` | the ratings, also as tables for rows |
| `src/player.cpp`, `src/search.cpp` | the players |
| `src/network.cpp` | the network, its files and its training |
| `src/tournament.cpp`, `src/results.cpp`, `src/record.cpp` | many games, tables, records |
| `src/human_game.cpp`, `src/console.cpp` | playing in the terminal |
| `src/commands*.cpp`, `src/player_text.cpp` | the commands and the texts for players |
| `python/` | the Python module and the script for web pages |

## Tests

`ctest` runs three programs in about twenty seconds. The rules are compared with a second, simple implementation for all
rows, and minimax and expectimax with a search without memory and without shortcuts, for all ratings on 1000 positions.
Players must give the same games with one and with four threads and on every processor. Files are read back, cut off at
every place and changed at random. The program runs in a pseudo terminal with keys, Ctrl-C, Ctrl-Z and small windows,
and every command runs with good and with wrong arguments. A short training must beat the players that do not
calculate. With the Python module there are two more tests; the one for web pages needs `selenium` and `chromedriver`
(in the path, or named by `CHROMEDRIVER`) and is skipped without them.

## Limits

- The largest tile is 32768.
- `play` and `watch` use the whole terminal only on systems with POSIX terminals. On Windows, where the program was
  compiled with MinGW-w64 but not run, keys need Return.
- The script for web pages was tried with Chrome and the generated page, not with Firefox.
- There is no web version of the program itself.
