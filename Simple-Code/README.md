# Simple-Code

Classic algorithms and data structures to run, to read and to watch. For people who learn them.

- **`algo`** solves 36 well-known problems in the terminal. Use it to check a solution made by hand, to compare it with
  your own program, or to look at the steps of a method.
- **`algoview`** draws lists, queues, heaps and trees in a window and shows what each operation does to them, step by step.

![The window of algoview with a search tree](docs/pictures/window.png)

## Build

You need CMake 3.16, a compiler for C++17 and, for the window, Qt 6 or Qt 5.15. Without Qt only `algo` is built. The tests use
GoogleTest, which is downloaded if it is not installed, and Python 3.8.

On Ubuntu 24.04:

```sh
sudo apt install cmake g++ qt6-base-dev libgtest-dev python3
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

The last line installs the programs, their manual pages, the completion for `bash` and an entry in the menu of the desktop below
`/usr/local`; `--prefix` and `DESTDIR` choose another place. With `qtbase5-dev` in place of `qt6-base-dev` Qt 5 is used.

The same steps with the packages of other systems. These names are given to help; only Ubuntu 24.04 was tested.

| System | Packages |
|---|---|
| Fedora | `sudo dnf install cmake gcc-c++ qt6-qtbase-devel gtest-devel python3` |
| macOS | `brew install cmake qt googletest python` |
| Windows | [MSYS2](https://www.msys2.org), then `pacman -S mingw-w64-ucrt-x86_64-{toolchain,cmake,ninja,qt6-base,gtest,python}` |

| Option of CMake | Meaning |
|---|---|
| `-DBUILD_WINDOWS=OFF` | only the console program |
| `-DQT_MAJOR=5` | this version of Qt, even if a newer one is there |
| `-DBUILD_TESTING=OFF` | no tests |
| `-DSANITIZE=address,undefined` | with the checks of GCC and Clang for wrong memory access and undefined behaviour |

## The console program

`algo list` shows all problems, `algo help PROBLEM` explains one of them, and `algo example PROBLEM` prints an input to try.

```console
$ algo sort 30 7 7 12
7 7 12 30
$ algo edit-distance garden warden2
2
$ algo change 1888
11
500 500 500 200 100 50 20 10 5 2 1
$ algo change --coins 4,6 7
none
$ algo factorial 30
265252859812191058636308480000000
$ algo wheels --path 0000 0003 0001
5
0000
0090
0091
0092
0093
0003
```

Without values the input comes from standard input or from the file behind `--file`. There, a list has its number of elements in
front. A graph always begins with the number of its nodes and edges:

```console
$ algo example dijkstra
5 5
1 2 4
1 3 1
3 2 2
2 4 5
5 1 1
1
$ algo example dijkstra | algo dijkstra --to 4
8
1 3 2 4
```

With `--steps` you see how the method gets there, on standard error:

```console
$ algo sort --method quick --steps 5 3 9 1 5
positions 0 to 4, pivot 9: 5 3 1 5 9
positions 0 to 3, pivot 5: 3 1 5 5 9
positions 0 to 1, pivot 3: 1 3 5 5 9
1 3 5 5 9
```

`--json` is for other programs, `--quiet` prints only the first line of the result:

```console
$ algo squares --json 21
{"problem":"squares","result":3,"summands":[16,4,1]}
$ algo change --quiet 1888
11
```

| Group | Problems |
|---|---|
| Texts | `edit-distance` `lcs` `missing-subsequence` |
| Amounts and numbers | `squares` `change-ways` `change` `factorial` `multiply` `reduce` `brackets` |
| Graphs and trees | `bellman-ford` `dijkstra` `floyd-warshall` `dfs` `bfs` `bipartite` `components` `centroid` `rotting` |
| Lists | `min-jumps` `max-subarray` `window-max` `inversions` `ropes` `balance` `refuel` `knapsack` `lca-bst` `sort` |
| Searching | `linear-search` `binary-search` `jump-search` `find-all` `matrix-search` `grid-path` `wheels` |

Each problem has a page in [docs/problems](docs/problems): the question, an example worked out by hand, the method, why it is right,
time and memory, and where it does not work.

Good to know:

- Only the result goes to standard output. Questions, steps and messages go to standard error.
- An input that is wrong or not complete is refused with a message that names the place. There is no result then.
- "No solution" and "not found" are the word `none` and exit status 1. No number has a second meaning.
- Positions in a list count from 0, nodes of a graph from 1. Fuel stops are given by their distance from the start.
- Exit status: 0 solved, 1 no solution, 2 wrong use or input, 3 a limit was reached or a file cannot be read or written.

## The window program

| | | |
|---|---|---|
| ![](docs/pictures/linked-list.svg) Linked list | ![](docs/pictures/stack.svg) Stack | ![](docs/pictures/ring-queue.svg) Ring queue |
| ![](docs/pictures/heap.svg) Heap | ![](docs/pictures/search-tree.svg) Search tree | ![](docs/pictures/trie.svg) Trie |
| ![](docs/pictures/two-stacks.svg) Queue from two stacks | ![](docs/pictures/binary-tree.svg) Binary tree | ![](docs/pictures/four-wheels.svg) Four wheels |

Press "Example" or "Random", then try the operations on the left. "Pause" and "Step" go through an animation one step at a time;
speed 0 shows the result at once. Every change can be undone; with thousands of elements the program remembers only the last changes, but
at least 20.

- On the page **Binary tree** you type a tree as its values by level, with `null` for a missing child: `9,4,12,null,6,10`. The
  operations work for every binary tree. For the distance and the common ancestor, click on two nodes first or type the values.
- On the page **Four wheels** you look for the fewest presses that turn the start into the target. One press turns one wheel by one
  digit, 9 and 0 are neighbours, and some combinations are forbidden. Try it by hand with the buttons, the mouse wheel or the arrow
  keys, then let the program show a shortest way or the search itself.

`F1` lists all keys. Inside a text field `Ctrl+C`, `Ctrl+A` and `Ctrl+Z` copy, select all and undo the typing. Everywhere else they clear the
page, show what the program is, and undo the last change.

Pages are saved as text and pictures as PNG or SVG. Two small files to open are in [examples](examples): a list and a tree. The pictures
on this page were made without a display, like this:

```sh
algoview --page heap --example --screenshot heap.svg
```

## Limits

- Values in lists, graphs and trees are whole numbers with 64 bits. Sums and distances of them are exact. `multiply` and `reduce` take
  numbers of any length, and the result of `factorial` has all its digits.
- `algo` ends with status 3 before it uses more than 1 GB; `--max-memory` changes this. Before a run that would take longer than about
  10 seconds it says so, if the size of the input tells it. For `bellman-ford` and `wheels --many` it does not: a graph with 100000 nodes
  can take a moment or more than a minute.
- Some problems need a table in memory: `lcs` and `missing-subsequence` for the product of both lengths, `knapsack` for the product of
  the number of items and the capacity, `change-ways` and, with unusual coins, `change` for all amounts up to the given one.
  `floyd-warshall` needs time for the cube of the number of nodes.
- A page of the window holds up to 20000 elements, a ring queue 64. Above 1500 elements the exchanges in a heap, the moving between two
  stacks and the way of the elements to their new places are not animated.
- The window has English texts only.

## Tests

`ctest` runs unit tests, the window through real key and mouse events, and both programs from outside. No display is needed. Results are
compared with simple methods that try all possibilities, on thousands of small random inputs. All `algo` commands in this file and on
the pages of the problems are run, too.

`tests/check_all.sh` builds and tests everything with GCC and Clang, with sanitizers, with Qt 6 and Qt 5, and tries the installed programs.

## Where things are

| Directory | Content |
|---|---|
| `src/methods` | one file for each method; no terminal, no window |
| `src/structures` | the data structures |
| `src/core` | large numbers, UTF-8 |
| `src/console` | reading input and printing results for `algo` |
| `src/pages` | the pages of `algoview`: operations, drawings, files, themes; without Qt |
| `src/window` | the window itself, with Qt |
