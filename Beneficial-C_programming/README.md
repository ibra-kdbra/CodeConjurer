# c: run C and C++ files like scripts

The command `c` compiles a C or C++ source file and runs the program at once:

```
$ c hello.c Ada Grace
Hello Ada!
Hello Grace!
```

The program is kept in a cache. As long as nothing has changed, the next start needs no compiler and takes about a
millisecond longer than the program itself. No file appears next to the source.

`c` is a front end for a compiler that is already installed. It works with GCC, Clang and TCC.

## Installation

Needed are a C compiler, a C++ compiler for C++ files, and CMake 3.16 or newer to build. On Ubuntu and Debian:

```
sudo apt install build-essential cmake
```

For all users, so that the first line `#!/usr/bin/c` works everywhere:

```
cmake -S . -B build
cmake --build build
sudo cmake --install build --prefix /usr
```

For one user, without root rights (`~/.local/bin` has to be in `PATH`):

```
cmake --install build --prefix ~/.local
```

Both install the program `c` and its manual page, `man c`.

Without an installation there is the file `c` in this directory. It compiles the command when it is called for the first
time and keeps the result in the cache directory of the user. The [examples](#examples) use it.

## Use

### In the command line

```
c FILE [ARGUMENT...]
c 'FILE... COMPILER-OPTION...' [ARGUMENT...]
```

The first argument says what to compile. If there is no file with exactly this name, it is split into words:

```
c hello.c one two                    compiles hello.c and runs it with two arguments
c 'main.c util.c -O3 -lm' one        several files and options
c 'src/*.cpp -std=c++20'             patterns
c "main.c -I 'my headers'"           quotes for names with blanks
```

Quotes, the backslash and the patterns `*`, `?` and `[...]` work as in the shell. Nothing else is special, so a `$` or `;`
in a name is only a character. The compiler gets the words in the given order, behind `-O2` and the options from the
environment. Everything after the first argument belongs to the program.

- Files that end in `.cc`, `.cp`, `.cxx`, `.cpp`, `.CPP`, `.c++` or `.C` are C++, and one of them is enough to use the C++
  compiler. A file without an extension is C. `-x c++` chooses a language, as usual.
- Assembler files, object files and libraries can stand among the words.
- The program runs in the current directory, gets the unchanged input, output, environment and signals, and finds the name of
  its source, as you have written it, in `argv[0]`. In fact `c` is gone by then: its process has become the program.
- Options after which there would be no program to run, such as `-c`, `-E` or `-o`, are refused. So are `--coverage` and, with
  GCC, `-fprofile-generate`: these programs write files to the directory in which they were compiled, and that is gone.

### In the first line of a file

Make the source file executable, and it starts like any other command:

```c
#!/usr/bin/c
```

More files and options may follow. Then the last word has to be `--`:

```c
#!/usr/bin/c circle.c -lm --
```

Relative names in this line, also behind `-I`, `-L` and `-include`, are looked for in the directory of the file and then
in the current directory. So the file can be started from everywhere:

```
$ tool/area 2
12.566
$ cd /tmp
$ ~/demo/tool/area 1
3.142
```

If `c` is in another place, use `#!/usr/bin/env c`, or `#!/usr/bin/env -S c circle.c -lm --` with options. Linux reads only
the first 255 characters of the line.

The compiler does not see this line, but it counts: messages, `__LINE__` and `assert` name the lines of your file.

With this line in `~/.zshrc`, the shell `zsh` starts `./hello.c` with `c` even if the file is not executable and has no
special first line:

```
alias -s c=c cpp=c
```

### Options

They are only recognized as the first argument.

| Option | Effect |
|---|---|
| `-h`, `--help` | prints a summary |
| `--version` | prints the version |
| `--check WORDS` | compiles and reports errors, but does not run the program |
| `--rebuild WORDS [ARGUMENT...]` | compiles even if there is a stored program, then runs it |
| `--verbose WORDS [ARGUMENT...]` | shows what is done, and the warnings of a stored program, then runs it |
| `--cache-info` | prints the place, the limit and the size of the cache |
| `--cache-clear` | removes all stored programs |

The last three before `--cache-info` can be combined: `c --check --verbose hello.c`.

### Environment

| Variable | Default | Effect |
|---|---|---|
| `CC` | `cc` | compiler for C, may have options: `CC='clang -fsanitize=address'` |
| `CXX` | `c++` | compiler for C++, may have options. If there is none and `CXX` is not set, the C compiler is used with the C++ library |
| `CFLAGS` | | more options for C |
| `CXXFLAGS` | | more options for C++ |
| `CPPFLAGS` | | more options for both |
| `C_CACHE_SIZE` | `5120` | limit of the cache in KB. With `0` nothing is stored. If it is no whole number, a warning says so and the default is used |
| `C_CACHE_PATH` | see below | directory of the cache |

### Exit status

The status is that of the program. If a signal ends the program, the caller sees this, too. If there was no program to run,
because of wrong use, a missing file, a missing compiler or an error in the source, the status is 1 and the reason is on
standard error. `c --check` tells such a case from a program that returns 1.

## The cache

The stored programs are in `$XDG_CACHE_HOME/c`, normally `~/.cache/c`, or in the directory `C_CACHE_PATH`. Without a home
directory it is `c-UID`, with the number of the user, in `TMPDIR` or `/tmp`. If they need more space than the limit, those that
were not used for the longest time are removed. Other files in this directory are never touched.

```
$ c --cache-info
place:    /home/ada/.cache/c/programs-v1-1000
limit:    5120 KB
used:     148 KB
programs: 5
$ c --cache-clear
removed programs: 5
```

A program is compiled again if one of these has changed:

- the content of a source, of a header or of another file that the compiler has read, no matter where it was found
- an object file or a library that was linked. Shared libraries, and all files below `/usr` and `/lib`, are compared by their size
  and their time stamps
- an option, its position, a variable that the compiler reads, or the compiler itself
- the place where a header is found, because there is a new one in front of it, or the answer to `__has_include`

Not noticed are

- new versions of shared libraries that are only used by other shared libraries. They take effect anyway
- the time of day in `__DATE__` and `__TIME__`: they tell when the stored program was compiled
- new versions of the static libraries of the system, if the linker does not know the option `--dependency-file` (GNU ld
  has it since version 2.35)
- a change in the very moment of the compilation, if the file is on a server whose clock is behind that of your computer

If it is not possible to find out what the compiler has read, nothing is stored and `c` compiles every time. This is so

- for unknown compilers, and for `-fmodules` and `-fprofile-use`
- for a `__has_include` whose name comes from a macro
- for thin archives, which contain only the names of their object files
- for names with a backslash or a tab with Clang, and with a line break with TCC, which do not write them exactly
- if one of the files was changed while the compiler was running. The next call compiles once more

`c --verbose` tells the reason.

Whoever can write to the cache decides what you run. So it is only used if the directory and all directories above it can
be written by nobody but you and root. A directory with write permission for a group is not good enough. If there is no
usable cache, a warning says why, and the program is compiled in a private temporary directory, which is removed as soon as
the program has started.

## Limits

- `c` needs a POSIX system. It is tested on Linux only.
- Headers are looked for in this order: the directory of the including file, the directories in the options, those of the
  system, the directories of the other sources, the current directory.
- With GCC, `__BASE_FILE__` is empty for a file with a special first line that is called by its bare name from its own
  directory.
- TCC does not list all files it has read, so `c` asks it a second time in another way. That works with TCC 0.9.27 from
  Ubuntu 24.04. TCC cannot compile C++.
- A program that is compiled from a pipe, as in `c /dev/stdin`, can have up to 64 MB of source text.

## Examples

The programs in `examples` can be started directly, without an installation. All of them explain themselves with `--help`,
except for the two greetings.

| Example | What it does | Needs |
|---|---|---|
| `greeting.c`, `greeting.cpp` | prints one line | |
| `numbers.c` | prints random numbers in a range | |
| `lookup.c` | prints all IPv4 and IPv6 addresses of a host | |
| `commits.c` | lists the latest commits of a repository on GitHub | `libcurl4-openssl-dev`, `libjansson-dev` |
| `cube.c` | shows a turning cube | `freeglut3-dev` |
| `robot.c` | shows a walking robot with a shadow and a mirror image; the mouse and many keys change the scene | `freeglut3-dev` |
| `tunes.sh` | plays tunes made from a short formula, or writes them to a WAV file | `alsa-utils` or `sox` to hear them |

```
$ examples/greeting.cpp
Good day from C++!
$ examples/numbers.c 3 5 7
7
7
6
$ examples/lookup.c 127.0.0.1
127.0.0.1
$ examples/tunes.sh -s 10 -o steps.wav steps
$ examples/robot.c --frames 100 --image robot.ppm
```

Three of them need libraries. The options for these stand in the head of the file for the direct start. With `c` in the
command line you name them yourself:

```
c 'examples/commits.c -lcurl -ljansson' -n 5 USER REPOSITORY
c 'examples/cube.c -lglut -lGLU -lGL'
c 'examples/robot.c -lglut -lGLU -lGL -lm'
```

The first lines of the examples are a trick that works without an installed `c`. The shell starts the file, and its second
command hands it over to the `c` of this directory. For the C compiler, the same lines are left out by `#if 0`:

```c
#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" "$0" "$@"
#endif
```

## Tests

```
cmake -S . -B build
cmake --build build
ctest --test-dir build -j 4
```

The tests need Python 3, and nothing else that has to be there: what is missing, for example Clang, TCC, Xvfb or
a library, is skipped, and `ctest -V` tells what. They use directories of their own and leave the cache of the user alone. For all of them:

```
sudo apt install python3 clang tcc zsh shellcheck xvfb freeglut3-dev libcurl4-openssl-dev libjansson-dev
```

`tests/unit.c` tests the parts of the command. The files `tests/test_*.py` start the finished command: `calls` is about the
command line and the compilation, `cache` about the cache, `running` about signals, terminals, odd names, full disks and other
users, `examples` about the programs in `examples`. `faults` builds the command with faults on purpose and checks that the
other tests find them.

With the sanitizers:

```
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build build-asan
ctest --test-dir build-asan -j 4
```
