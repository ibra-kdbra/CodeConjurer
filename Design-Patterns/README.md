# Design patterns in C++

The 23 classic object-oriented design patterns as small programs that you can build, run, change and take apart. There are three ways to use this project:

- **to learn**: `patterns` explains each pattern and runs an example of it with your own input;
- **to teach**: every example prints the same bytes on each run, and each pattern has tests that notice when somebody breaks the code;
- **to build**: the library [patternkit](kit/README.md) contains tested parts for your own programs, seven blocks for nine of the patterns.

```console
$ patterns run strategy --amount 6 --till 4x2,3x4,1x5
greedy  4 1 1        3 coins
fewest  3 3          2 coins
most    1 1 1 3      4 coins
$ patterns run observer --stock 6 --book -2,+20 --trace
~ the display is created
~ the ledger is created
~ the buyer is created
~ the shelf tells listener 1 of 3 about -2
stock 4
~ the shelf tells listener 2 of 3 about -2
~   the ledger notes booking 1
~ the shelf tells listener 3 of 3 about -2
order 16, fewer than 5 are left
~   the buyer logs off until the delivery comes
~ the buyer logs on again
~ the shelf tells listener 1 of 3 about 20
stock 24
~ the shelf tells listener 2 of 3 about 20
~   the ledger notes booking 2
~ the shelf tells listener 3 of 3 about 20
2 bookings: 2 sold, 20 delivered
~ the buyer is destroyed
~ the ledger is destroyed
~ the display is destroyed
```

## Build

A compiler for C++17, CMake 3.16 or newer and, for the unit tests, GoogleTest. On Ubuntu 24.04:

```sh
sudo apt install g++ make cmake libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build
build/bin/patterns list
```

`ctest --test-dir` needs CMake 3.20; with an older version write `cd build && ctest`. Without another choice the build type is Release. Without GoogleTest everything is built except the unit tests, and CMake says so. These options may be useful:

| Option | Effect |
|---|---|
| `-DCMAKE_BUILD_TYPE=Debug` | for a debugger |
| `-DCMAKE_CXX_STANDARD=20` | another version of C++ |
| `-DBUILD_SHARED_LIBS=ON` | shared instead of static libraries |
| `-DBUILD_TESTING=OFF` | only the program, without tests, examples of the building blocks and benchmark |

The same commands work inside each of the folders `behavioral`, `creational` and `structural`; the program then contains only the patterns of this folder.

Installation of the program and of the headers of patternkit:

```sh
cmake --install build --prefix ~/.local
```

## The patterns

| Pattern | In one line | Command |
|---|---|---|
| [Chain of Responsibility](behavioral/chain_of_responsibility.hpp) | a request goes from one handler to the next until one takes it | `patterns run chain-of-responsibility` |
| [Command](behavioral/command.hpp) | a change is an object that can be kept, combined and undone | `patterns run command` |
| [Interpreter](behavioral/interpreter.hpp) | each rule of a small language is a class, a sentence is a tree | `patterns run interpreter` |
| [Iterator](behavioral/iterator.hpp) | walks through a collection without knowing how it is stored | `patterns run iterator` |
| [Mediator](behavioral/mediator.hpp) | objects that depend on each other only talk to one in the middle | `patterns run mediator` |
| [Memento](behavioral/memento.hpp) | saves the state of an object without showing what is in it | `patterns run memento` |
| [Observer](behavioral/observer.hpp) | tells everybody who is interested that something has changed | `patterns run observer` |
| [State](behavioral/state.hpp) | an object behaves differently in each state, one class for each | `patterns run state` |
| [Strategy](behavioral/strategy.hpp) | one of several algorithms is chosen and handed over | `patterns run strategy` |
| [Template Method](behavioral/template_method.hpp) | the order of the steps is fixed, derived classes fill them in | `patterns run template-method` |
| [Visitor](behavioral/visitor.hpp) | adds computations to a fixed set of classes from outside | `patterns run visitor` |
| [Abstract Factory](creational/abstract_factory.hpp) | creates parts that belong together, from one family at a time | `patterns run abstract-factory` |
| [Builder](creational/builder.hpp) | one list of vehicles becomes a train or a sheet of figures | `patterns run builder` |
| [Factory Method](creational/factory_method.hpp) | the class of a new object is decided somewhere else | `patterns run factory-method` |
| [Prototype](creational/prototype.hpp) | new objects are made by copying a prepared one | `patterns run prototype` |
| [Singleton](creational/singleton.hpp) | one object for the whole program, and why that is often a bad idea | `patterns run singleton` |
| [Adapter](structural/adapter.hpp) | makes a class usable through an interface it was not written for | `patterns run adapter` |
| [Bridge](structural/bridge.hpp) | what is drawn and how it is drawn, each in its own family of classes | `patterns run bridge` |
| [Composite](structural/composite.hpp) | single things and groups of them are used in the same way | `patterns run composite` |
| [Decorator](structural/decorator.hpp) | adds abilities to single objects by wrapping them | `patterns run decorator` |
| [Facade](structural/facade.hpp) | one simple function in front of several complicated parts | `patterns run facade` |
| [Flyweight](structural/flyweight.hpp) | many equal objects share one | `patterns run flyweight` |
| [Proxy](structural/proxy.hpp) | a stand-in that controls the way to another object | `patterns run proxy` |

The folder names lead to the explanations: [behavioral](behavioral/README.md), [creational](creational/README.md), [structural](structural/README.md). They are the same texts that `patterns show NAME` prints.

## The program

```console
$ patterns --help
usage: patterns list
       patterns show NAME
       patterns run NAME [options]
       patterns run --all [--trace]
       patterns --help | --version

  list         all patterns: name, category, one line of explanation
  show NAME    explanation of one pattern
  run NAME     run its example; "patterns run NAME --help" lists the options
  run --all    run all examples one after another
  --trace      also show which objects are created, called and destroyed

A unique beginning of a NAME is enough: "patterns run obs".

exit status: 0 success, 1 wrong input of an example or output not written,
             2 wrong command line
```

Each example except the one for Singleton has options for your own input. Wrong input leads to a message and a status:

```console
$ patterns run facade --help
usage: patterns run facade [options]

Facade: one simple function in front of several complicated parts

  --data LINES  PLACE,VALUE in each line; lines are separated by ; or line ends
                (default: north,3;south,4;north,5)
  --style NAME  text or markdown (default: text)
  --trace       also show which objects are created, called and destroyed
  --help        this text
$ patterns run facade --data "roof,-2.5;cellar,11;roof,4"
roof    2 values  -2.5 to 4.0   mean 0.8
cellar  1 value   11.0 to 11.0  mean 11.0
$ patterns run facade --data "roof,-2.5;cellar"; echo "status $?"
patterns: line 2: a comma between place and value is missing in "cellar"
status 1
$ patterns run obsever; echo "status $?"
patterns: unknown pattern "obsever"; did you mean observer?
status 2
```

`--trace` shows what happens behind the result. Its lines begin with `~`:

```console
$ patterns run chain --amount 450 --trace
~ the team lead is created
~ the department head is created
~ the director is created
~ the team lead passes the request on
~   the department head approves
450: approved by the department head
~ the team lead is destroyed
~ the department head is destroyed
~ the director is destroyed
```

## Three examples

A composite: a stage of the plan is asked for its hours in the same way as a single task, whatever it consists of.

```console
$ patterns run composite
moving house, in turn   11 h
  pack, at once         5 h
    books               3 h
    kitchen             5 h
  drive                 2 h
  unpack                4 h
work 14 h, duration 11 h
```

A command: every change of a seating plan is an object, so that it can be taken back. The three commands between `party` and `end` are one step. The planner reads its commands from a file or, with `-`, from the standard input.

```console
$ printf 'seat 1 Anna\nparty\nswap 1 4\nseat 1 Ben\nseat 2 Clara\nend\nshow\nundo\nshow\n' | patterns run command --script -
1 Ben, 2 Clara, 4 Anna
1 Anna
```

A bridge: the same shapes are drawn by one of two targets, here with characters.

```console
$ patterns run bridge --target text
.........
.+-----+.
.|     |.
.+-----+.
.........

*........
.**......
...**....
.....**..
.......**
```

## Where to find what

| Folder | Content |
|---|---|
| [behavioral](behavioral), [creational](creational), [structural](structural) | the patterns: for each one a header, a source file, the stored output and a test |
| [common](common) | what the examples share: options, texts, point and rectangle, trace |
| [kit](kit) | the building blocks, their examples, tests and benchmark |
| [program](program) | the main function of `patterns` |
| [tests](tests) | tests of the finished program, the documentation, the headers and the installation |

To read an example, begin with its header: a comment at each class says which role it plays in the pattern. The function at the end of the source file runs the scene.

## Building blocks

| Block | What it does |
|---|---|
| `Signal`, `ConcurrentSignal` | calls connected functions; safe if they connect and disconnect meanwhile |
| `History` | undo and redo with macros, a limit, merging of steps and a mark for the saved state |
| `FactoryRegistry` | creates objects by a key |
| `SharedStore`, `ConcurrentSharedStore` | equal values share one object |
| `TransitionTable`, `StateMachine` | states and events as a table that can be checked for gaps |
| `Cloneable` | a value with an object of any derived class, copied completely |
| `Lazy`, `ConcurrentLazy` | a value that is created at its first use |

[The page of patternkit](kit/README.md) describes them with examples and measured costs.

## Tests

`ctest --test-dir build` runs everything in less than a minute, without network and display:

- the output of each example, compared byte by byte with a stored text;
- unit tests for each pattern and each block. Some of them use random input with a fixed start and compare the result with a second, simpler calculation, for instance the chances of dice with all possible throws, one after another;
- wrong and hostile input for each option;
- mistakes that the compiler has to find, such as a second object of a singleton;
- each header alone and included twice;
- the installation, with a small project of its own that uses the installed package;
- the commands, outputs and links of the README files.

All tests also run clean with the address and undefined behaviour sanitizers:

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build build-asan
ctest --test-dir build-asan
```

The same holds for the thread sanitizer; write `-fsanitize=thread` instead.

## Limits

- Tested on Ubuntu 24.04 with GCC 13.3 and Clang 18.1. For Windows the project was only compiled, with MinGW-w64 (GCC 13), but never run. The code has provisions for MSVC and macOS, which are not tested.
- The examples show patterns, not finished products: the seating plan has no window, the train is drawn with characters, and nobody hears the melody.
- `patterns run flyweight` counts the waveforms and the numbers that stand for them in the melody. The names of the notes, the pointers and the table of the pool are not included.
- The width of a text is counted in code points. Characters that take two places in a terminal, or none, make columns uneven.
- Input has limits, which `--help` or the message names. A throw of dice, for instance, can have up to 100 levels of brackets.

## Sources and credits

The patterns and their names come from the book *Design Patterns: Elements of Reusable Object-Oriented Software* by Erich Gamma, Richard Helm, Ralph Johnson and John Vlissides (Addison-Wesley, 1994). The explanations, scenes and programs here are not taken from it; whoever wants to know more should read it.

The program uses only the C++ standard library. The tests use [GoogleTest](https://github.com/google/googletest).
