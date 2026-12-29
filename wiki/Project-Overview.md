All projects of this repository in alphabetical order. The texts are generated from the main [README](https://github.com/ibra-kdbra/CodeConjurer/blob/main/README.md) with `python3 scripts/order.py`; edit them there.

Every project is built, tested and started in the same way, see [Getting Started](Getting-Started).

---

<!-- OVERVIEW START -->
## Atari games

**Directory**: [`Atari-Games`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Atari-Games) · **Written in**: C, C++17, SFML · **Programs**: `tetris`, `snake`, `ai2048`

Three small games, each with something to look into:

- **[Tetris](https://github.com/ibra-kdbra/CodeConjurer/blob/main/Atari-Games/Tetris)** for the text terminal, in C without any library.
- **[Snake](https://github.com/ibra-kdbra/CodeConjurer/blob/main/Atari-Games/Snake)** in a window, with open or closed edges and a leaderboard.
- **[2048](https://github.com/ibra-kdbra/CodeConjurer/blob/main/Atari-Games/2048_AI)** in the terminal, with computer players, statistics, games that can be replayed, and a network that learns the game.

```console
$ ./conjure run Atari-Games ai2048 move 2,4,0,0,0,0,0,0,0,0,0,0,0,0,8,0
right
```

<div align="center">
<img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Atari-Games/Snake/doc/snake.png" width="360" alt="Snake with open edges: the snake leaves the field at the top and comes in again at the bottom">
</div>

---

## Beneficial-C programming

**Directory**: [`Beneficial-C_programming`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Beneficial-C_programming) · **Written in**: C11 · **Programs**: `c`

`c` runs C and C++ files like scripts. It compiles the file and starts the program at once; the next time it takes the finished program from a cache, which costs about a millisecond. If a source, a header, a library, an option or the compiler has changed, it is compiled again.

```console
$ ./conjure run Beneficial-C_programming c Beneficial-C_programming/examples/greeting.cpp
Good day from C++!
```

With a special first line a source file becomes a command of its own, with its options if it needs any:

```c
#!/usr/bin/c circle.c -lm --
```

It works with GCC, Clang and TCC, with several files at once, and hands over input, output, signals and the exit status unchanged. Among the examples are a walking robot with a shadow and a mirror image, and tunes that are made from one short formula.

---

## Chess 3D

**Directory**: [`Chess_3D`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Chess_3D) · **Written in**: C++20, OpenGL

Chess against the computer or against each other, on a board that can be turned and zoomed. The computer plays on ten levels, knows all rules and lets you take back moves. Games are saved and opened as PGN files. Everything on the screen, from the pieces to the letters, is calculated by the program.

&emsp; <img alt="The board of chess-3d in the middle of a game" width="600" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Chess_3D/doc/board.png">

It also works without a display, for example to find the best move:

```console
$ ./conjure run Chess_3D chess-3d --headless bestmove --level 6 --seed 1 --fen "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1" 2>&1
move Rd8#
coordinates d1d8
score mate 1
depth 1
nodes 20
time 0.000
```

---

## Chess Engine

**Directory**: [`Chess_Engine`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Chess_Engine) · **Written in**: C++17 · **Programs**: `chess_uci`, `chess_perft`

A chess engine in C++17 that speaks UCI, so any chess program can use it as an opponent or for analysis. It searches with several threads, has a small board of its own to play with the mouse, and a tool that proves the move generator by counting positions.

```bash
./conjure run Chess_Engine chess_uci     # the engine, also usable by hand: position startpos moves e2e4, go depth 10
./conjure run Chess_Engine chess_perft 5 # counts all positions after 5 moves
```

---

## Collatz

**Directory**: [`Collatz`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Collatz) · **Written in**: C++17 · **Programs**: `hailstone`

`hailstone` follows the sequences of the [Collatz conjecture](https://en.wikipedia.org/wiki/Collatz_conjecture) for numbers of any size, also with a hundred thousand digits, and searches ranges of numbers for the longest sequences and the highest values.

```console
$ ./conjure run Collatz hailstone seq 27 --head 4 --tail 3
       0  27
       1  82
       2  41
       3  124
     ...  105 values omitted
     109  4
     110  2
     111  1

start          27
status         complete
steps          111
odd steps      41
even steps     70
peak           9232
peak digits    4
peak position  77
stopping time  96
```

---

## CPP20 Develop

**Directory**: [`CPP20_Develop`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/CPP20_Develop) · **Written in**: C++20

`kit`, a header-only library of small building blocks for C++20: arrays and views, optional and variant, generators, text, strong types, enumerations that know their names, signals, sorted sets, and a binary format that can read data from strangers. It needs nothing but the standard library, and each part can be used alone.

```cpp
kit::generator<const std::string&> names(const folder& top)
{
    co_yield top.name;
    for (const folder& each : top.content)
        co_yield kit::elements_of(names(each));  // as fast for deep folders as for flat ones
}

for (const std::string& name : names(home)) std::cout << name << ' ';
```

A project takes it as a subdirectory or as an installed package: `find_package(kit 1.0 REQUIRED COMPONENTS generator text)`.

---

## Customized Operators

**Directory**: [`Customized_Operators`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Customized_Operators) · **Written in**: C++17 · **Programs**: `opword-demo`

`opword`, a header-only C++17 library for words as operators: `17 /mod/ 5`, `x <is> 1 or 4`, `1 <lt>= x <lt> 5`. You define your own words in one line, comparisons between signed and unsigned numbers are right, and an optimising compiler leaves nothing of it but the function call.

```cpp
inline constexpr auto gcd = opword::define<struct gcd, opword::star>([](int a, int b) { return std::gcd(a, b); });

std::cout << 6 *gcd* 4;       // 2
```

---

## Design Patterns

**Directory**: [`Design-Patterns`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Design-Patterns) · **Written in**: C++17 · **Programs**: `patterns`

The 23 classic design patterns as small programs to build, run and take apart. `patterns` explains each one, when to use it and when not, shows a run with your own input, and names the shorter way that modern C++ offers. The header library `patternkit` contains tested parts for your own programs.

```console
$ ./conjure run Design-Patterns patterns run strategy --amount 6 --till 4x2,3x4,1x5
greedy  4 1 1        3 coins
fewest  3 3          2 coins
most    1 1 1 3      4 coins
$ ./conjure run Design-Patterns patterns run interpreter --throw 'best 3 of 4d6' --at-least 15
best 3 of 4d6
  lowest 3, highest 18, mean 12.2446 (15869/1296)
  at least 15: 300 of 1296, 23.15 %
```

---

## Dump C++

**Directory**: [`Dump_c++`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Dump_c%2B%2B) · **Written in**: C++17 · **Programs**: `abidump`

`abidump` shows what a compiled C++ library still knows about its source code: symbols, virtual tables with the function in every slot, and classes with their base classes. `diff` compares two versions of a library and tells which changes break the programs that use it. It reads ELF files, also those built for other machines, and never runs them.

For `struct Car : Vehicle, Radio` in a library, `abidump libfleet.so vtables Car --ids` prints:

```text
VTable for Car:
    [0] Car::~Car() [complete]
    [1] Car::~Car() [deleting]
    [2] Car::wheels() const
    [3] Vehicle::name() const
    [4] Car::tune(double)
    [5] Car::open(int, bool)
  Part for Radio, 16 bytes behind the start of the object:
    [0] non-virtual thunk to Car::~Car() [complete]
    [1] non-virtual thunk to Car::~Car() [deleting]
    [2] non-virtual thunk to Car::tune(double)
```

---

## File Lock Socket

**Directory**: [`FileLockSocket`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/FileLockSocket) · **Written in**: C++17, OpenSSL · **Programs**: `filelock`

`filelock` protects a file with a password: as an encrypted copy, or on its way to another computer over the network. It uses AES-256-GCM with a key made by scrypt, notices every change to the data, and reports success only after the other side has proved that the file is stored.

```bash
./conjure run FileLockSocket filelock encrypt notes.txt       # writes notes.txt.fls
./conjure run FileLockSocket filelock decrypt notes.txt.fls
./conjure run FileLockSocket filelock --help                  # also how to send and receive
```

---

## GenXPassword

**Directory**: [`GenXPassword`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/GenXPassword) · **Written in**: C++17, Qt 6 · **Programs**: `genxpass`, `GenXPassword`

A password generator with a window (Linux, Windows, macOS) and a command line program. It takes its randomness from the operating system, guarantees every kind of character you select, makes passphrases as well, shows the exact entropy, and clears a copied password from the clipboard again. In five languages.

<div align="center">
<img alt="The window in the light theme" width="300" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/GenXPassword/screenshots/1.png"> <img alt="The window in the dark theme" width="300" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/GenXPassword/screenshots/2.png">
</div>

---

## Hangman

**Directory**: [`Hangman`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Hangman) · **Written in**: C++17, SFML · **Programs**: `hangman`

Guess the word before the drawing is complete, in a window or in the terminal. 195 English words with hints are built in; your own list is a simple text file, so the game is also good for learning vocabulary.

<div align="center">
<img alt="A round of Hangman with some letters guessed" width="420" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Hangman/doc/hangman.png">
</div>

---

## Inject Hook

**Directory**: [`InjectHook`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/InjectHook) · **Written in**: C++17, Linux and Windows

A small library that redirects the calls of a function to another function while the program is running: to log or measure calls, to replace the clock in a test, or to extend a program for which only the binary exists. The original function stays callable, and hooks can be installed and removed while other threads call it. What cannot be hooked safely is refused with a reason.

```cpp
hook::Hook<int(int, int)> guard;

int logged(int a, int b) {
    const int result = guard.original(a, b);  // the function as it was
    std::printf("  add(%d, %d) = %d\n", a, b, result);
    return result;
}

if (auto error = guard.install(&add, &logged)) std::puts(error.message());
```

It works on x86-64 with Linux and Windows and on 32-bit Windows, and only inside the own process. The tool `hookinfo` tells whether a function can be hooked.

---

## introspective

**Directory**: [`introspective`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/introspective) · **Written in**: C++20 · **Programs**: `first`, `foreign`, `binding`, `inspector`, `json`, `lua_example`

C++20 has no reflection: a program cannot ask a class which members it has. With this header it can. You declare variables and functions in a slightly different form, and the compiler knows the list with names, types and addresses. An object does not get bigger, and nothing happens at run time.

```cpp
struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double) = 20;
    MemDeclReadonly(current, double) = 18;
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(heating, () const -> bool) { return current < target; }
};
```

This is enough to show, save or compare any object, or to use the class in Lua after one line:

```cpp
introspective::lua::Register<Thermostat, Thermostat()>(L);
```

```lua
local t = Thermostat.new()
print(t:step(2.5), t:heating())   --> 22.5  true
```

```console
$ ./conjure run introspective first
target = 20
current = 18
step: function with 1 parameter(s)
heating: function with 0 parameter(s)
```

---

## JavaScript compiler

**Directory**: [`JS-compiler`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/JS-compiler) · **Written in**: C++17 · **Programs**: `jsteps`

`jsteps` runs programs in a subset of JavaScript and shows every step on the way: tokens, syntax tree, bytecode and execution. It has an interpreter and a compiler with a virtual machine, and both give the same results.

```console
$ ./conjure run JS-compiler jsteps -e 'const square = n => n * n; console.log([1, 2, 3].map(square));'
[ 1, 4, 9 ]
$ ./conjure run JS-compiler jsteps compile -e 'console.log(2 + 3 * 4);'
source "<text>"

function f0 "<program>" length=0 parameters=0 registers=6 carriers=1
    ; 1: console.log(2 + 3 * 4);
    global r2, "console"               @1:1
    get r1, r2, "log"                  @1:9
    set r5, 3
    mul r4, r5, 4                      @1:19
    set r5, 2
    add r3, r5, r4                     @1:15
    call r0, r1, 1                     @1:9 "console.log"
    return undefined
```

---

## JSON Converter

**Directory**: [`JsonConverter`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/JsonConverter) · **Written in**: C++17 · **Programs**: `jsonconv`

A C++17 library that reads, changes and writes JSON exactly, and `jsonconv`, a tool that does the same in the shell and converts between JSON, JSON Lines and CSV. Errors name line and column.

```console
$ echo '[{"a": 1}, {"b": "x,y", "a": null}]' | ./conjure run JsonConverter jsonconv convert --from json --to csv
a,b
1,
,"x,y"
```

---

## Kalman Filtering Simulation

**Directory**: [`Kalman-Filtering-Simulation`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Kalman-Filtering-Simulation) · **Written in**: C++17, Eigen, SDL2 (viewer) · **Programs**: `kfsim`, `kfview`

A vehicle drives over a plane, and a Kalman filter works out where it is from GPS, a gyroscope and beacons, each with noise and faults. `kfsim` runs scenarios and compares a linear, an extended and an unscented filter with the truth, `kfview` shows a run in a window, and the library `kfs` contains the filters for your own programs.

<div align="center">
<img alt="The viewer: the vehicle on its way with GPS fixes, beacons and the estimate" width="520" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Kalman-Filtering-Simulation/doc/viewer.png">
</div>

```console
$ ./conjure run Kalman-Filtering-Simulation kfsim compare --scenario turns --runs 20 --from 30 2>/dev/null
scenario  sharp turns at constant speed
seeds     1 and the following, 20 in all

            position error, m   heading     speed   gyro offset      NEES        GPS fixes    wrong
filter      RMSE    largest      deg         m/s   at end, deg/s  (expected)  used refused   beacons
lkf         4.37      25.18    28.63        0.96               -    4.09 (4)  2979       1         -
ekf         2.72      10.60     1.99        0.79           0.012    3.18 (5)  2923       4         -
ukf         2.72      10.59     1.96        0.79           0.012    3.14 (5)  2923       4         -
```

---

## Key To Value

**Directory**: [`KeyToValue`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/KeyToValue) · **Written in**: C11 · **Programs**: `k2v`

A C library and the tool `k2v` for simple configuration files with one `name = "value"` per line. It hands out typed values, says exactly what is wrong and where, and changes single values without disturbing comments and order.

```console
$ printf '# demo\nport = "8080"\nhosts = ["10.0.0.1", "10.0.0.7"]\n' > /tmp/app.k2v
$ ./conjure run KeyToValue k2v get /tmp/app.k2v hosts
10.0.0.1
10.0.0.7
```

---

## Marble Marcher

**Directory**: [`MarbleMarcher`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/MarbleMarcher) · **Written in**: C++20, SDL2, OpenGL 3.3

A game: roll a glass marble over three-dimensional fractals to the flag, as fast as you can. The landscapes are calculated while you play, down to the grain of the rock and the blades of grass, and the marble collides with exactly the shape that you see. There are 36 levels with gold, silver and bronze times; some are planets, and some move under the marble.

<img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/MarbleMarcher/doc/levels.jpg" width="720" alt="Four levels: a rock in the desert, a torn red sail on a meadow, blue arches in the snow, an overgrown ruin">

Mouse and keyboard or a game controller, own levels as text files, and replays that can be watched and checked:

```sh
MarbleMarcher
MarbleMarcher --level-file my.level
MarbleMarcher --replay run.replay --time 2 --render picture.ppm
```

---

## Matrix Screen Saver

**Directory**: [`Matrix_ScreenSaver`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Matrix_ScreenSaver) · **Written in**: C11 · **Programs**: `matrix`

`matrix`, a screen saver for the terminal: random characters fall down the columns, with a bright head and a dark end. It can repeat a picture exactly and write pictures as text.

```console
$ ./conjure run Matrix_ScreenSaver matrix --print 64x10 --seed 2026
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
```

---

## Mojan

**Directory**: [`Mojan`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Mojan) · **Written in**: C17 · **Programs**: `mojan`

A small text editor for the terminal, in C17 with nothing but the C library. It uses the usual keys (Ctrl+S, Ctrl+F, Ctrl+Z), shows twelve languages in colours, and takes care of your text: if the disk is full, the program is killed or the terminal is closed, you still have the old file or a complete copy of the new text.

Keys can also come from a file or a pipe, which is useful for scripts:

```console
$ printf '<C-f>resize<Down>' | ./conjure run Mojan mojan --replay - --size 11x72 Mojan/src/mem.c
        if (want > SIZE_MAX / 2 / size)
            return false;
    }
    memcpy(&old, block, sizeof old);
    old = mem_resize(old, want * size);
    if (!old)
        return false;
    memcpy(block, &old, sizeof old);
    *room = want;
Mojan/src/mem.c  C                                       Line 69, Col 15
Find: resize                                                      2 of 2
```

```bash
./conjure run Mojan mojan notes.txt
```

---

## Naive Circuit Simulator

**Directory**: [`NaiveCircuitSimulator`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/NaiveCircuitSimulator) · **Written in**: C++17, SDL2 (editor) · **Programs**: `nodewise`, `nodewise-editor`

`nodewise` calculates electric circuits of any shape: resistors, capacitors, inductors, diodes and controlled sources, at rest, over a range of voltages, with alternating current or over time. A circuit is a text file, or a drawing made in the small editor. If there is no solution, it says why.

```console
$ printf 'V1 a 0 12\nR1 a m 2\nR2 m 0 4\n' | ./conjure run NaiveCircuitSimulator nodewise -
operating point
node         voltage
a               12 V
m                8 V

part         voltage         current           power
V1              12 V            -2 A           -24 W
R1               4 V             2 A             8 W
R2               8 V             2 A            16 W

power: 24 W delivered, 24 W absorbed
```

---

## ofxAsync

**Directory**: [`ofxAsync`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/ofxAsync) · **Written in**: C++17 · **Programs**: `console-example`

An addon for openFrameworks that runs functions in the background, so that `update()` and `draw()` stay fast. A task can be cancelled, and its result or its error arrives in the main thread. The part that does the work is a small library in C++17 without dependencies, which can be used in any program:

```cpp
background::Pool pool(2);

pool.submit([] { return loadHeights("heights.txt"); })
    .onSuccess([&](std::vector<float> values) { heights = std::move(values); })
    .onFailure([&](std::exception_ptr error) { message = background::messageOf(error); });

pool.dispatch();  // in the main thread, once per frame: runs the callbacks
```

```console
$ ./conjure run ofxAsync console-example
counting: 25 % 50 % 75 % 100 %
there are 25997 prime numbers below 300000
the endless task was cancelled
loading failed: the file does not exist
                                     ....+++#.
                                 .....++####++.....
                         .......++#++##########++++++.
                ...+.........+++###################+++.
            ......+++#######++######################+..
     #############################################++...
            ......+++#######++######################+..
                ...+.........+++###################+++.
                         .......++#++##########++++++.
                                 .....++####++.....
                                     ....+++#.
```

---

## OpenGL examples

**Directory**: [`OpenGL_examples`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/OpenGL_examples) · **Written in**: C++17, OpenGL 3.3

Twenty-four small programs in C++17 for OpenGL 3.3 and later. Each shows one technique of real-time graphics, from the first triangle to shadows, water, grass, clouds and materials described by physics. Move through the scene, switch the technique on and off with a key, and read in the folder of the example how it works.

<img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/OpenGL_examples/doc/water.png" width="240" alt="water"> <img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/OpenGL_examples/doc/volumetric_light.png" width="240" alt="volumetric light"> <img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/OpenGL_examples/doc/pbr_lighting.png" width="240" alt="materials">

Everything in the scenes is calculated: shapes, textures, landscapes and skies. Every example also draws into a file without a window: `water/build/water --render water.png`.

---

## PFAD

**Directory**: [`PFAD`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/PFAD) · **Written in**: C++17, ptrace, DWARF · **Programs**: `calltrace`

`calltrace` starts a program and reports every call of its functions with the names, types and values of all arguments, without changing the program or adding output statements. It needs only debug information (`-g`), follows threads and child processes, and can count calls or write JSON.

For a small shop program, `calltrace -r -x shop::digits ./shop` prints (`-x` leaves a function out):

```text
main()   shop.cpp:13
  shop::total(const Item& item = {name = "nail\n5 cm", count = 100, price = 0.05}, float discount = 0.5)   shop.cpp:8
  = 2.5
  shop::print(Kind kind = Kind::tool, const char* text = "nail\n5 cm", double* sum = 0x7fffffffece8 -> 2.5)   shop.cpp:10
= 2
```

---

## Pipes Screen Saver

**Directory**: [`Pipes_ScreenSaver`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Pipes_ScreenSaver) · **Written in**: C11 · **Programs**: `pipes`

`pipes`, a screen saver for the terminal: a pipe grows over the window in straight pieces and bends, and comes in again at the opposite side in another colour. It can repeat a picture exactly and write pictures as text.

```console
$ ./conjure run Pipes_ScreenSaver pipes --print 64x10 --seed 5 --pipes 3 --style round --cross join --frames 100
    │     │ │         │        ╭┼──    ────────┼────┼─╮  ││  ││
    │     ├─┤         │ ╭───┬─╮││              ╰─╮  │ ╰──┼┼──╯│
    │     │ │         ├─╯   │ │││                │  │ ╭──┼╯   │
    ╰─────┼─┼─────────┼─────┤ ├┼╯                ╰──┤ ╰──┼────┤
          │ │         ├─────┼─┤│╭────╮              │    │    │
          │ │         │     │  ││    │              │    │    │
          │ │         │     │  ││    │            ╭─┼┬──┬╯    │
          │ │         │     │  ││    ╰─────────╮  │ ││  ╰╮╭──╮│
────╮     │ │         │     │  ││              │  ╰─┤│   ││  │├─
    │     │ │         │     ╰──╯│              │    ├╯   ││  ││
```

---

## Pong

**Directory**: [`POng`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/POng) · **Written in**: C++17, SDL2 · **Programs**: `pong`

The classic table tennis game, for one player against the computer or for two at one keyboard, with mouse, keys or controller. Where the ball meets the paddle decides where it goes.

<div align="center">
<img alt="A rally: the ball flies towards the right paddle" width="420" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/POng/doc/pong.png">
</div>

---

## Project generator

**Directory**: [`Template_Language_Generator`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Template_Language_Generator) · **Written in**: C++17 · **Programs**: `cgen`

`cgen` creates a new C or C++ project that builds without a warning, passes its first test and can be installed right away: sources, Makefile, CMake build, README, licence and, if wanted, a git repository. In a terminal it asks for what it needs to know, with options it runs without a question. Files that exist already are never replaced.

```console
$ ./conjure run Template_Language_Generator cgen "Weather Station" --yes --no-config --lang c++ --license MIT --author "Jane Doe" --dry-run
Weather-Station/.gitignore
Weather-Station/CMakeLists.txt
Weather-Station/LICENSE
Weather-Station/Makefile
Weather-Station/README.md
Weather-Station/src/greeting.cpp
Weather-Station/src/greeting.hpp
Weather-Station/src/main.cpp
Weather-Station/tests/test_greeting.cpp
```

```bash
./conjure run Template_Language_Generator cgen
```

---

## Random Utility tools

**Directory**: [`Random_Utility_tools`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Random_Utility_tools) · **Written in**: C++17 · **Programs**: `bnk2mml`, `bnk2opl`, `bnk2sbi`, `ibk2mml`, `ibk2opl`, `ibk2sbi`, `csvtowjini`, `opndumper`, `fmdemo`

Converters for the instruments of the first sound cards, with FM synthesis from the time of AdLib and Sound Blaster. They turn `.BNK` and `.IBK` banks into text for the music languages VGMCK and SiON, into banks for OPL3 drivers or into `.SBI` files, and say what the target cannot hold:

```console
$ ./conjure run Random_Utility_tools fmdemo bnk /tmp/demo.bnk
$ ./conjure run Random_Utility_tools bnk2mml /tmp/demo.bnk --select flute --to sion-opl 2>&1
bnk2mml: 1 instrument uses vibrato, which #OPL@ has no place for; it is lost (1 "FLUTE")
#TITLE{Patches from demo.bnk};

#OPL@0{0 2 // FLUTE
  00 06 04 06 01 02 30 00 00 02 00
  00 08 04 07 01 01 04 00 00 01 00
};
```

Two more programs make patch lists for MIDI sequencers and read the instruments of an old PC-98 sound driver. `fmdemo` writes small examples, so everything can be tried without old files.

---

## Regular Expression Convertors

**Directory**: [`Regular_Expression_Convertors`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Regular_Expression_Convertors) · **Written in**: C++17 · **Programs**: `regauto`

`regauto` turns a regular expression into an epsilon-NFA, an NFA, a DFA and the smallest DFA, as tables, pictures for Graphviz or JSON. It also tells whether two expressions mean the same, and if not, gives a shortest word that makes the difference.

```console
$ ./conjure run Regular_Expression_Convertors regauto convert --to min '(go|no)+'
Minimal DFA of (go|no)+
3 states, start 0, accepting 2

    state | [gn] | o
----------+------+---
->  0     | 1    | -
    1     | -    | 2
  * 2     | 1    | -

-> start   * accepting   - no transition
No transition anywhere on: any other
The dead state is left out: where a transition is missing, the word is rejected.
$ ./conjure run Regular_Expression_Convertors regauto compare '(p|q)*' '(p*q*)*'
equivalent
```

---

## SFML Multithread Verlet

**Directory**: [`SFML_Multithread_verlet`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/SFML_Multithread_verlet) · **Written in**: C++17, SFML · **Programs**: `verlet-run`, `verlet-bench`, `verlet-view`

Thousands of discs fall into a box, collide and pile up. Several threads share the work, and the result is the same down to the last bit for any number of them. The physics is a library without a window; around it there are a command line program, a benchmark and a live view (`./conjure run SFML_Multithread_verlet verlet-view`).

<div align="center">
<img alt="Thousands of coloured discs swash through a box and pile up at its walls" width="520" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/SFML_Multithread_verlet/doc/jet.png">
</div>

```console
$ ./conjure run SFML_Multithread_verlet verlet-run --discs 1500 --seconds 3
scene            jet, seed 1, box 120 x 80, disc radius 0.5
discs            1500 of 1500, 12.3 % of the box
simulated time   3.000 s in 1440 steps
threads          4
kinetic energy   1988648.045
potential energy 826709.035
overlap          largest 0.01616, average 0.00160 diameters in 430 pairs
largest speed    67.749
checksum         238e17a64eb5f6ef
```

---

## Simple Turso

**Directory**: [`simple_turso`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/simple_turso) · **Written in**: C++17, OpenGL 3.3, SDL2

`lanthorn`, a small real-time 3D renderer: a C++17 library, a viewer to walk through scenes, and commands that draw, measure, check and convert files without a window. Many lights with shadows, walking figures, fog and ambient occlusion; the picture is the same for every number of threads.

<img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/simple_turso/docs/courtyard.png" width="480" alt="A courtyard with columns, a turning ring, a walking figure and coloured lamps">

```sh
lanthorn view courtyard.scene.json
lanthorn render courtyard.scene.json -o courtyard.png --size 800x450 --ssao --shadows soft
```

---

## Simple-Code

**Directory**: [`Simple-Code`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Simple-Code) · **Written in**: C++17, Qt · **Programs**: `algo`, `algoview`

Classic algorithms and data structures to run, to read and to watch. `algo` solves 36 well-known problems in the terminal, shows how the method gets there and explains why it is right:

```console
$ ./conjure run Simple-Code algo sort --method quick --steps 5 3 9 1 5 2>&1
positions 0 to 4, pivot 9: 5 3 1 5 9
positions 0 to 3, pivot 5: 3 1 5 5 9
positions 0 to 1, pivot 3: 1 3 5 5 9
1 3 5 5 9
$ ./conjure run Simple-Code algo edit-distance garden warden2
2
```

`algoview` draws linked lists, queues, heaps, search trees and tries in a window and shows step by step what each operation does.

&emsp; <img alt="The window of algoview with a search tree" width="600" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Simple-Code/docs/pictures/window.png">

---

## SimpleSDL2 Game Template

**Directory**: [`simplesdl2_game_template`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/simplesdl2_game_template) · **Written in**: C++20, SDL2

A start for your own real-time strategy game. Units are selected with the mouse, sent to a place, and find the shortest way around walls. There is a map editor, maps can be saved, and the README shows step by step how to add your own kinds of units and keys.

&emsp; <img alt="Twelve units go through an opening in a wall" width="500" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/simplesdl2_game_template/doc/gate.png">

The simulation is a library that knows nothing about windows, so games can be tested with small scripts:

```console
$ printf 'unit 100 100\nselect 1\ngo 700 400\nrest\nprint\n' > /tmp/way.txt && ./conjure run simplesdl2_game_template game --headless --script /tmp/way.txt 2>&1
1 700.00 400.00 resting -
```

---

## Static page generator

**Directory**: [`staticpagegen`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/staticpagegen) · **Written in**: C11 · **Programs**: `staticpagegen`

`staticpagegen` makes a web page and a Gopher menu for every directory of a tree. A second run writes only what has changed and never touches files that are not its own.

```bash
./conjure run staticpagegen staticpagegen -h -o /tmp/site wiki   # then open /tmp/site/xhtml/index.xhtml
```

---

## System monitor

**Directory**: [`SystemMonitor`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/SystemMonitor) · **Written in**: C++17 · **Programs**: `monitor`

`monitor` shows in the terminal how busy processors and memory are and which processes are responsible, with sorting, a filter and signals. For scripts it writes one measurement as text or JSON.

```bash
./conjure run SystemMonitor monitor
./conjure run SystemMonitor monitor --once --sort mem
```

---

## Terminal File Manager

**Directory**: [`Terminal_File_Manager`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Terminal_File_Manager) · **Written in**: C++17 · **Programs**: `tfm`

`tfm` shows the directory, its parent and a preview side by side, and copies, moves, renames and deletes in the background while you go on working. Deleted files go to the trash of the desktop, almost everything can be undone, and an interrupted move never leaves you without a complete file.

```
~/trip  5/10
 music/                      │ 2 days.csv                  │ Train to Innsbruck  9:12, pl…
 trip/                       │ 10 things to do before ….txt│ Hut booked until Sunday
 .profile                    │ backup.sh*                  │
                             │ map.pdf@!                   │ Bring:
                             │ notes.txt                   │         - map 1:25000
                             │ photos/                     │         - head lamp
                             │ route.bin                   │         - größe Jacke, 2 Paa…
                             │ songs@                      │
                             │ tickets/                    │
                             │ .settings                   │
                             │                             │
                             │                             │
-rw-r--r-- anna users 129 2026-05-17 14:03
```

```bash
./conjure run Terminal_File_Manager tfm ~/Documents
```

---

## Thread Pool

**Directory**: [`Thread_Pool`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Thread_Pool) · **Written in**: C++17 · **Programs**: `crew_first_steps`, `crew_count_primes`, `crew_bounded_queue`

`crew`, a header-only C++17 library for many short jobs on a fixed number of threads: results and exceptions come back, loops run in parallel, and the end is clean.

```cpp
crew::Pool pool;                                             // one thread per hardware thread
std::future<int> answer = pool.submit([] { return 6 * 7; });
std::cout << answer.get() << "\n";                           // prints 42
```

---

## Tokenizer Tok

**Directory**: [`Tokenizer_tok`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Tokenizer_tok) · **Written in**: C11 · **Programs**: `tok`

A C library that splits source code into tokens according to a table of language rules, and `tok`, a highlighter for the terminal built on it. C, C++, Python and JavaScript are ready-made, and other languages are a table away. The texts of all tokens together always give the source again.

```console
$ printf 'int main(void) { return 0x2A; } // answer\n' > /tmp/a.c
$ ./conjure run Tokenizer_tok tok --format tokens /tmp/a.c | head -8
0 1:1 type "int"
1 1:4 separator " "
2 1:5 function "main"
3 1:9 separator "("
4 1:10 type "void"
5 1:14 separator ")"
6 1:15 separator " "
7 1:16 separator "{"
```

---

## Trigonometric-Functions

**Directory**: [`Trigonometric-Functions`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/Trigonometric-Functions) · **Written in**: C++17, OpenGL

Shows the graphs of sine, cosine, tangent and their inverse functions. Switch them on and off, zoom in, read exact values with the mouse, and follow a point on the curves or on the unit circle.

&emsp; <img alt="Graphs of all six functions" width="600" src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/Trigonometric-Functions/doc/graph.png">

The same pictures and tables of values can be written to files, also without a display:

```console
$ ./conjure run Trigonometric-Functions TrigonometricFunctions --table --functions sin,cos,tan --unit degrees --x=0:90 --step 30 2>&1
                  x                sin                cos                tan
                  0                  0                  1                  0
                 30                0.5     0.866025403784      0.57735026919
                 60     0.866025403784                0.5      1.73205080757
                 90                  1                  0                  -
```

---

## ViteFA config

**Directory**: [`ViteFA_config`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/ViteFA_config) · **Written in**: C++17, OpenSSL

`vitefa` keeps the settings of your programs in one place and brings them to many machines. You change a setting once; within a fraction of a second it is in the shared memory of every machine that belongs to the environment. Programs read it there without a network request, and go on reading the last known values if the network or all servers are away.

```sh
vitefa env add shop
vitefa set shop title 'Summer sale'
vitefa read title --env shop          # Summer sale
```

One C++17 program is server, follower, agent and administration tool; a small library reads the settings in C and C++ programs. All connections use TLS 1.3, and every administrator, agent and follower has a key of its own.

---

## Volumetric Clouds

**Directory**: [`volumetric-clouds`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/volumetric-clouds) · **Written in**: C++20, OpenGL 3.3, Qt 6

A laboratory for clouds: a landscape under a sky, and in it clouds that are calculated live by ray marching through three-dimensional noise. Fly through them, move the sun from noon to night, change the clouds until they look right, and keep the result as a preset or as a picture.

<img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/volumetric-clouds/docs/fair-weather.png" width="360" alt="Fair weather clouds over green hills"> <img src="https://raw.githubusercontent.com/ibra-kdbra/CodeConjurer/main/volumetric-clouds/docs/sunset.png" width="360" alt="Closed layer of clouds at sunset">

It draws with the graphics card, or with the processor alone where there is none, for example on a server:

```sh
volumetric-clouds --preset dusk --render dusk.png --size 1280x720
volumetric-clouds --render frame%03d.png --frames 50 --interval 0.5
```

---

## WordProc

**Directory**: [`WordProc`](https://github.com/ibra-kdbra/CodeConjurer/tree/main/WordProc) · **Written in**: C++17, Qt 6 or 5.15

A small word processor for letters, notes and short reports, in C++17 with Qt 6 or 5.15: fonts, styles, lists, tables, pictures and links, several documents in one window, search and replace, print preview and PDF, in six languages. It reads and writes OpenDocument (`.odt`), HTML, Markdown and plain text.

A text is never lost: a file is only replaced when the new content is complete and on the disk, unsaved documents come back after a crash, and the program names what a format cannot hold before it saves.

It also converts files without a window or a display:

```console
WordProc --convert-to odt letter.md
WordProc --convert-to pdf --output out.pdf letter.odt
```
<!-- OVERVIEW END -->
