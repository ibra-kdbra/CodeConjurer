# Mojan

Mojan is a small text editor for the terminal, written in C17 with nothing but the C library. It starts at once, needs
no configuration, shows source code in colours, and uses the usual keys: Ctrl+S saves, Ctrl+F searches, Ctrl+Q quits,
F1 shows everything else.

```console
$ mojan --replay keys --size 12x64 hello.c
#include <stdio.h>

int main(void)
{
    puts("hello");
    if (a[0]) f("x");
}
~
~
~
hello.c *  C                                       Line 3, Col 1
Find: int                     1 of 1, continued at the other end
```

(This is a search in `hello.c`. Section [Without a terminal](#without-a-terminal) explains the command.)

## Build and install

A C17 compiler and either CMake 3.16 or newer or `make` are enough. On Ubuntu 24.04:

```sh
sudo apt install gcc make cmake
```

With CMake:

```sh
cmake -B build
cmake --build build
(cd build && ctest --output-on-failure)
sudo cmake --install build
```

With `make` alone:

```sh
make
make check
sudo make install PREFIX=/usr/local
```

`PREFIX` and `DESTDIR` work as usual, and `make uninstall` with the same values removes the files. Both ways install the
program, a manual page (`man mojan`) and the licence.

For the current user only, without root:

```sh
./install.sh
./install.sh --uninstall
```

This installs into `~/.local` (or another directory with `--prefix DIR`), creates missing directories and says so if
`~/.local/bin` is not in `PATH`. An installation that is interrupted leaves an older program working.

## Usage

```
mojan [OPTION]... [+LINE[:COLUMN]] [FILE]
```

| Example | Meaning |
|---|---|
| `mojan` | an empty document |
| `mojan notes.txt` | opens the file; if it does not exist, it is created when it is saved |
| `mojan +12:5 main.c` | starts in line 12, column 5 |
| `mojan -R log.txt` (`--read-only`) | no change is possible |
| `mojan --tab-width 8 Makefile` | distance of the tab stops, 1 to 16; the default is 4 |
| `mojan --spaces tool.py` | the Tab key inserts spaces |
| `mojan --syntax shell setup` | colours for this language whatever the name is; `none` for no colours |
| `mojan --list-syntax` | prints the languages |
| `mojan --no-autoclose a.c` | brackets and quotes are not closed automatically |
| `mojan --osc52 a.txt` | copied text also goes to the clipboard of the terminal (escape sequence OSC 52) |
| `mojan --colour 16 a.c` | `auto`, `never`, `16`, `256` or `full` colours |
| `mojan --help`, `mojan --version` | print and end |

`--` ends the options. Options that should always apply can be put into the variable `MOJAN_OPTIONS`, for example
`MOJAN_OPTIONS="--spaces --tab-width 2"`; those of the command line come after them and win.

The exit status is 0 after quitting, 1 if the file could not be opened or the system reported another error, and 2 for
wrong use.

### Keys

| Key | Effect |
|---|---|
| Ctrl+S | save; asks for a name if there is none |
| Ctrl+O, F12 | save under another name; `~/` stands for the home directory |
| Ctrl+Q | quit; asks if there are unsaved changes. Pressed three times it discards them |
| Ctrl+F | find while typing. Enter or Down: next match, Up: previous one, Tab or Ctrl+J: stay there, Esc: back to the start |
| F3, Shift+F3 | next and previous match of the last search |
| Ctrl+R | find and replace; for each match: `y` yes, `n` no, `a` all, `q` quit |
| Ctrl+T | in a search: switch between exact and any case |
| Ctrl+G | go to a line (`12`) or to a line and column (`12:5`) |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+A | select all |
| Ctrl+C, Ctrl+X, Ctrl+V | copy, cut, paste; copy and cut take the whole line if nothing is selected |
| arrow keys, Page Up, Page Down | move |
| Ctrl+Left, Ctrl+Right | word by word |
| Home, End | first character of the line (a second time: column 1), end of the line |
| Ctrl+Home, Ctrl+End | start and end of the text |
| Shift with these keys | select |
| Tab, Shift+Tab | indent and indent less: at the cursor, or all selected lines |
| Ctrl+K and any key | inserts that key as it is, for example Ctrl+K Tab a tab, or Ctrl+K Ctrl+A the byte 01 |
| Esc | removes the selection, cancels a question |
| Alt+Z | stops the program as Ctrl+Z does elsewhere; `fg` in the shell brings it back |
| Ctrl+L | draws the screen again |
| F1 | shows the keys |

Search takes small letters for both cases; a capital letter in the search text makes it exact. In the questions with an
input line, Up brings back earlier answers (except in the search).

Enter keeps the indentation of the line. In source code an opening bracket or quote brings its closing one if nothing
follows it directly; typing the closing one then steps over it, and Backspace removes both.

### Languages

```console
$ mojan --list-syntax
c            .c .h
c++          .cpp .cc .cxx .hpp .hh .hxx
csharp       .cs
java         .java
javascript   .js .mjs .cjs
json         .json
make         Makefile makefile GNUmakefile .mk
markdown     .md .markdown
python       .py
shell        .sh .bash
sql          .sql
typescript   .ts .mts .cts
```

A file without a known name is also recognised by a first line such as `#!/usr/bin/env python3`.

The background of the terminal is not changed. The colours are of medium brightness, so that they can be read on black
and on white. How many are used is found from `COLORTERM` and `TERM`; with `NO_COLOR` or on a terminal without colours,
matches and the selection are shown in inverse video.

## What happens to files

- Bytes that were not edited stay as they are: line ends (LF and CR LF, also mixed), a missing line end at the end, a
  byte order mark, NUL bytes and invalid UTF-8. New lines get the line end that most lines have. Only a new last line of
  a text gets a line end by itself.
- Saving writes the whole text to a new file in the same directory, flushes it to the disk, gives it the owner, the
  rights and the attributes of the old one, and then moves it over the old one. After an error the old file is as it was,
  and the message names the reason. If a computer loses power or the program is killed meanwhile, the file has either the
  old or the new content; a file `.mojan-` with 16 digits may be left over.
- A symbolic link stays a link; the file behind it is replaced.
- A file with several hard links, in a directory where no file can be created, or with something mounted on it is
  overwritten in place. Before that, the space is reserved and the new text is written to `NAME.save`, which is removed at
  the end. If an error occurs, the old content is put back. If the program is killed while it overwrites the file,
  `NAME.save` has the new text; the copy gets this name only when it is complete. If there is no directory for this copy,
  Mojan asks first.
- Before a file is replaced that was not opened, or that another program has changed since, Mojan asks.
- If the program is ended by a signal, for example because the terminal was closed, unsaved text goes to `NAME.save`
  (`mojan.save` for a document without a name).
- `NAME.save` gets a number at its end if there is already such a file. It is in the home directory or in `TMPDIR` if the
  directory of the file cannot be written to. Only the owner can read it. The next start with the same file mentions the
  newest one.

## Without a terminal

`--replay` presses the keys that are described in a file and prints the result: the `screen`, the `text`, one letter for
the colour of each column (`colours`), or `nothing`. This is useful for scripts and tests.

```console
$ printf 'foo bar foo\n' > words
$ printf '<C-r>foo<Enter>foofoo<Enter>a<C-s>' | mojan --replay - --dump text words
foofoo bar foofoo
$ cat words
foofoo bar foofoo
```

The screen at the top was made with this file `keys`:

```
<Down><Down><Down><Down><End><Enter>if (a[0]) f("x");<C-f>int<Down>
```

Characters stand for themselves, line breaks in the key file mean nothing, and other keys have names between `<` and
`>`, with `C-`, `S-` and `A-` for Ctrl, Shift and Alt. `<lt>` is the character `<`. There are also `<paste>text</paste>`,
`<resize 10x40>`, `<wait 500>` (milliseconds), `<bytes 1b 5b 41>` (as they come from a terminal) and `<# a remark>`. The
manual page lists the names. A mistake in the file is reported with line and column.

## Limits

- The whole file is kept in memory. A file of 100 MB with 2 million lines opened in 0.6 seconds and needed 160 MB on the
  computer where this was measured (`mojan --replay empty --dump nothing big.txt`, 4 virtual processors); replacing a
  word in all of its lines took 1.3 seconds more and 460 MB, most of it for undo.
- Undo keeps up to 128 MB of changes; the oldest go first, the latest one always stays.
- Lines longer than 256 kB are shown without colours.
- Windows larger than 1000 rows or 4000 columns are used up to this size.
- Colours are found by rules for words, strings, comments and the like, not by a parser. In JavaScript a slash after a
  closing brace is taken for the start of a regular expression. Shell scripts with several here documents in one line are
  coloured only for the first one.
- Characters of scripts that are written from right to left appear in the order of the file, from left to right.
- Emoji that are joined to one picture are shown as their parts.
- Text is always taken for UTF-8; bytes that are not appear as `<ff>`.
- One file at a time, and no line wrapping: long lines move sideways, marked with `<` and `>`.

## How it is built

| Files in `src` | Task |
|---|---|
| `mem`, `utf8`, `width_table.h` | allocation that can fail, characters and their width |
| `text`, `history`, `doc` | lines in a gap buffer, undo, editing commands |
| `syntax`, `words`, `highlight` | colours: a state for the start of each line, worked out only as far as needed |
| `find` | search in linear time |
| `keys` | bytes of a terminal to keys |
| `fileio` | reading, saving, rescuing |
| `editor`, `screen` | what the keys do, and the picture of the window in memory |
| `replay` | keys from a file |
| `terminal`, `session`, `main` | the real terminal, signals, the event loop, the command line |

Everything but the last line forms a library without any terminal code; the tests use it directly. The widths in
`width_table.h` come from the Unicode data of Python 3: `python3 tools/make_width_table.py > src/width_table.h` writes
them again.

## Tests

`ctest` (or `make check`) runs:

- `base`, `doc`, `keys`, `screen`, `syntax`, `editor`: every part with examples and random input. `doc` compares 300 000
  random changes with a slow and simple model, including cursor, undo and colours. `screen` shows the updates on a small
  terminal in memory and compares it with the picture. `syntax` compares the files in `tests/marks`, one for each
  language, and complete lists of keywords.
- `files`: saving while each system call fails once or from then on, for nine reasons and four kinds of files; every
  allocation fails once.
- `terminal`: the program on a pseudo terminal, with signals, closed and blocked terminals, all kinds of sizes, stopping
  and going on, large pastes, and `SIGKILL` while saving, also in place.
- `fuzz`: random content and keys. With Clang and `-DMOJAN_FUZZER=ON` this is a target for libFuzzer.
- `cli`, `install`: the command line, the `Makefile` and the ways to install.

With the sanitizers of GCC or Clang:

```sh
cmake -B build-san -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS="-O1 -fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build build-san
(cd build-san && ctest --output-on-failure)
```
