The projects by topic, with the language and libraries they use and their state.

The tables are generated from [`scripts/projects.json`](https://github.com/ibra-kdbra/CodeConjurer/blob/main/scripts/projects.json); edit that file instead of this page.

**Status:** ✅ builds and has automated tests · 🔨 builds, no automated tests · 📖 needs a manual setup

<!-- CATEGORIES START -->
## 🔐 Security & Cryptography

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [File Lock Socket](Project-Overview#file-lock-socket) | Encrypt files and send them over the network with one tool, filelock: tampering, truncation and wrong passwords are detected. | C++17, OpenSSL | ✅ tested |
| [GenXPassword](Project-Overview#genxpassword) | Password and passphrase generator with exact strength figures: a translated Qt program and the command genxpass. | C++17, Qt 6 | ✅ tested |
| [Inject Hook](Project-Overview#inject-hook) | Redirects the calls of a function while the program is running, to log, measure or replace them. | C++17, Linux and Windows | ✅ tested |

---

## ♟️ Engines & Simulation

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [Chess Engine](Project-Overview#chess-engine) | UCI chess engine with a full search and tapered evaluation, and an optional board window to play against it. | C++17 | ✅ tested |
| [Naive Circuit Simulator](Project-Overview#naive-circuit-simulator) | nodewise calculates circuits of any shape: operating point, DC sweep, AC and transient analysis, as a library, a command and an editor. | C++17, SDL2 (editor) | ✅ tested |
| [Kalman Filtering Simulation](Project-Overview#kalman-filtering-simulation) | Position and heading of a vehicle from GPS, gyroscope and beacons: linear, extended and unscented Kalman filters, compared with the truth over many runs. | C++17, Eigen, SDL2 (viewer) | ✅ tested |
| [SFML Multithread Verlet](Project-Overview#sfml-multithread-verlet) | Thousands of colliding discs on several threads, with the same result to the last bit for any number of threads. | C++17, SFML | ✅ tested |
| [Simple Turso](Project-Overview#simple-turso) | Small real-time 3D renderer: a library, a viewer and commands that draw without a window. | C++17, OpenGL 3.3, SDL2 | ✅ tested |
| [SimpleSDL2 Game Template](Project-Overview#simplesdl2-game-template) | A base for real-time strategy games: selecting units, ways around walls, a map editor. | C++20, SDL2 | ✅ tested |

---

## 🛠️ Compilers & Language Tools

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [JavaScript compiler](Project-Overview#javascript-compiler) | jsteps, a compiler, virtual machine and interpreter for a part of JavaScript that shows every step from the tokens to the bytecode. | C++17 | ✅ tested |
| [Regular Expression Convertors](Project-Overview#regular-expression-convertors) | regauto turns regular expressions into ε-NFA, NFA, DFA and minimal DFA, matches words and compares two expressions. | C++17 | ✅ tested |
| [Tokenizer Tok](Project-Overview#tokenizer-tok) | Table-driven tokenizer library for C, C++, Python, JavaScript and your own languages, with the highlighter tok. | C11 | ✅ tested |
| [Project generator](Project-Overview#project-generator) | cgen creates C and C++ projects with sources, tests, Makefile, CMake build, README and licence that build and pass at once. | C++17 | ✅ tested |

---

## 📚 Libraries & Frameworks

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [JSON Converter](Project-Overview#json-converter) | Strict JSON library and the tool jsonconv: check, format, query, change, compare, and convert to JSON Lines and CSV. | C++17 | ✅ tested |
| [Key To Value](Project-Overview#key-to-value) | K2V configuration files: a C library that reads typed values and changes single ones in place, and the tool k2v. | C11 | ✅ tested |
| [Thread Pool](Project-Overview#thread-pool) | crew, a header-only thread pool: results, exceptions, follow-ups, a bounded queue, parallel loops and a clean end. | C++17 | ✅ tested |
| [ofxAsync](Project-Overview#ofxasync) | Library and openFrameworks addon for tasks in the background, with results, errors and cancellation in the main thread. | C++17 | ✅ tested |
| [introspective](Project-Overview#introspective) | Header that lets a C++20 program list the members of its classes, with a complete binding for Lua. | C++20 | ✅ tested |
| [Customized Operators](Project-Overview#customized-operators) | opword, a header-only library for words as operators: 17 /mod/ 5, x <is> 1 or 4, and your own words in one line. | C++17 | ✅ tested |
| [CPP20 Develop](Project-Overview#cpp20-develop) | kit, a header-only C++20 library: arrays, variant, generators, text, strong types, enumerations with names, signals, serialization. | C++20 | ✅ tested |

---

## 🧮 Algorithms & Data Structures

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [Simple-Code](Project-Overview#simple-code) | algo solves 36 classic problems and shows how; algoview draws lists, heaps and trees and what happens to them. | C++17, Qt | ✅ tested |
| [Design Patterns](Project-Overview#design-patterns) | The 23 classic patterns as programs with your own input, and patternkit, a header library with tested parts for your programs. | C++17 | ✅ tested |
| [Collatz](Project-Overview#collatz) | hailstone calculates Collatz sequences for numbers of any size and searches ranges for records. | C++17 | ✅ tested |

---

## 🔧 Developer & System Tools

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [Beneficial-C programming](Project-Overview#beneficial-c-programming) | The command c runs C and C++ files like scripts and keeps the compiled programs in a cache. | C11 | ✅ tested |
| [Dump C++](Project-Overview#dump-c) | abidump: symbols, virtual tables and classes of compiled C++ libraries, and which changes between two versions break programs. | C++17 | ✅ tested |
| [Mojan](Project-Overview#mojan) | Text editor for the terminal with the usual keys, undo, search and colours for twelve languages. It takes care that no text is lost. | C17 | ✅ tested |
| [PFAD](Project-Overview#pfad) | calltrace: reports every function call of a program with the names, types and values of all arguments. | C++17, ptrace, DWARF | ✅ tested |
| [Random Utility tools](Project-Overview#random-utility-tools) | Converters for FM instruments of old sound cards and for MIDI patch lists that report everything the target cannot hold. | C++17 | ✅ tested |
| [Static page generator](Project-Overview#static-page-generator) | staticpagegen makes a web page and a Gopher menu for every directory of a tree and updates only what has changed. | C11 | ✅ tested |
| [System monitor](Project-Overview#system-monitor) | monitor, a process monitor for the terminal with sorting, a filter and signals, and one measurement as text or JSON for scripts. | C++17 | ✅ tested |
| [Terminal File Manager](Project-Overview#terminal-file-manager) | tfm: three columns, preview, copying in the background, trash and undo. Needs only the C++ standard library. | C++17 | ✅ tested |
| [ViteFA config](Project-Overview#vitefa-config) | Configuration service that brings settings to shared memory on many machines, encrypted and crash-safe. | C++17, OpenSSL | ✅ tested |
| [WordProc](Project-Overview#wordproc) | Word processor for OpenDocument, HTML, Markdown and text that never loses a document. | C++17, Qt 6 or 5.15 | ✅ tested |

---

## 🎮 Games

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [Atari games](Project-Overview#atari-games) | Tetris for the terminal, Snake in a window, and 2048 with computer players and a network that learns the game. | C, C++17, SFML | ✅ tested |
| [Chess 3D](Project-Overview#chess-3d) | Chess against the computer on a 3D board that can be turned, with PGN games and commands without a window. | C++20, OpenGL | ✅ tested |
| [Hangman](Project-Overview#hangman) | Hangman in a window or the terminal, with hints, statistics, 195 words and support for your own lists. | C++17, SFML | ✅ tested |
| [Marble Marcher](Project-Overview#marble-marcher) | Game: roll a glass marble over fractals that are calculated while you play, in 36 levels. | C++20, SDL2, OpenGL 3.3 | ✅ tested |
| [Pong](Project-Overview#pong) | Table tennis for one player against the computer or for two, with mouse, keyboard or controller. | C++17, SDL2 | ✅ tested |

---

## 🖼️ Graphics & Visualization

| Project | Description | Technologies | Status |
|---------|-------------|--------------|--------|
| [Matrix Screen Saver](Project-Overview#matrix-screen-saver) | matrix, falling characters for the terminal, with options for colour, speed and characters and pictures that can be repeated. | C11 | ✅ tested |
| [OpenGL examples](Project-Overview#opengl-examples) | 24 examples of real-time graphics, from a first triangle to water, clouds and physical materials. | C++17, OpenGL 3.3 | ✅ tested |
| [Pipes Screen Saver](Project-Overview#pipes-screen-saver) | pipes, growing pipes for the terminal, with options for number, style, crossings and colour and pictures that can be repeated. | C11 | ✅ tested |
| [Trigonometric-Functions](Project-Overview#trigonometric-functions) | Graphs and exact values of sine, cosine, tangent and their inverse functions, in a window or as files. | C++17, OpenGL | ✅ tested |
| [Volumetric Clouds](Project-Overview#volumetric-clouds) | Laboratory for clouds that are calculated live, with a sky from noon to night. | C++20, OpenGL 3.3, Qt 6 | ✅ tested |
<!-- CATEGORIES END -->
