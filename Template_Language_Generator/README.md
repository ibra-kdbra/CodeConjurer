# cgen

cgen creates the skeleton of a C or C++ project: sources, a first test, a Makefile, a CMake build,
a README, a licence and, if wanted, a git repository. The result builds without a warning, passes
its test and can be installed right away. In a terminal the program asks for what it needs to
know; with options it runs without a question, for scripts.

## Build and install

cgen is made for Linux. It needs a C++17 compiler and CMake 3.16 or newer, and uses no other library.
On Ubuntu 24.04:

```sh
sudo apt install g++ cmake make libgtest-dev git
cmake -S . -B build
cmake --build build -j4
sudo cmake --install build
```

GoogleTest is only needed for the tests; if it is not installed, CMake downloads it, and
`-DBUILD_TESTING=OFF` leaves the tests out. git is only needed for `--git` and `--commit`.

A plain `Makefile` does the same without CMake: `make`, `make check`, `make install`,
`make uninstall`, with `PREFIX`, `DESTDIR` and `DEST`. `make install DEST="$HOME/bin"` puts the
program into exactly this directory. The program is one file that contains all templates and
licences and can be copied anywhere.

## With questions

An empty answer takes the default. A choice is answered with its number, its text, or the first
letters of the text.

```text
$ cgen
Name of the project: Weather Station
Description, one line: Reads the sensors on the roof
Language
   1) C (default)
   2) C++
Choice [1]: c++
Standard
   1) C++11
   2) C++14
   3) C++17 (default)
   4) C++20
   5) C++23
Choice [3]: 
Kind
   1) executable (default)
   2) library
Choice [1]: 
Linking
   1) static
   2) dynamic (default)
Choice [2]: 
Build files
   1) make
   2) cmake
   3) both (default)
Choice [3]: make
With a first test
   1) yes (default)
   2) no
Choice [1]: 
License
   1) Unlicense          The Unlicense (default)
   2) CC0-1.0            Creative Commons Zero v1.0 Universal
   3) MIT                MIT License
   4) ISC                ISC License
   5) 0BSD               BSD Zero Clause License
   6) BSD-1-Clause       BSD 1-Clause License
   7) BSD-2-Clause       BSD 2-Clause "Simplified" License
   8) BSD-3-Clause       BSD 3-Clause "New" or "Revised" License
   9) Apache-2.0         Apache License 2.0
  10) MPL-2.0            Mozilla Public License 2.0
  11) LGPL-3.0-only      GNU Lesser General Public License v3.0 only
  12) LGPL-3.0-or-later  GNU Lesser General Public License v3.0 or later
  13) GPL-2.0-only       GNU General Public License v2.0 only
  14) GPL-2.0-or-later   GNU General Public License v2.0 or later
  15) GPL-3.0-only       GNU General Public License v3.0 only
  16) GPL-3.0-or-later   GNU General Public License v3.0 or later
  17) AGPL-3.0-only      GNU Affero General Public License v3.0 only
  18) AGPL-3.0-or-later  GNU Affero General Public License v3.0 or later
  19) none               No licence, all rights reserved
Choice [1]: MIT
Copyright holder [Jane Doe]: 
Create a new directory
   1) yes (default)
   2) no
Choice [1]: 
Create a git repository
   1) yes    with a first commit (default)
   2) empty  a repository without a commit
   3) no
Choice [1]: 1

  Directory     Weather-Station
  Name          Weather Station
  Description   Reads the sensors on the roof
  Language      C++17
  Kind          executable, dynamic
  Build files   make
  Tests         yes
  License       MIT
  Copyright     2026 Jane Doe
  Repository    with a first commit

Create the project? [Y/n] yes
Created Weather-Station

  cd Weather-Station
  make && make check
  ./out/bin/Weather-Station
```

Nothing is written before the last question is answered. Ctrl-C and the end of the input stop the
program at any question. A wrong answer is asked again with the reason. An earlier answer cannot be
changed: answer the last question with `n`, which creates nothing, and start again.

## With options

The same project without a question:

```text
$ cgen "Weather Station" --yes --description "Reads the sensors on the roof" --lang c++ \
    --build make --license MIT --author "Jane Doe" --commit
Created Weather-Station

  cd Weather-Station
  make && make check
  ./out/bin/Weather-Station
$ cd Weather-Station
$ make -s && make -s check
passed: out/tests/test_greeting
$ ./out/bin/Weather-Station Ada
Hello, Ada!
```

If the standard input or the standard error is not a terminal, nothing is asked, also without `--yes`.

| Option | Meaning | Default |
|---|---|---|
| `NAME` | name of the project, see below | asked for |
| `-d`, `--description TEXT` | one line for the README and the build files | empty |
| `--title TEXT` | title of the README, any text | `NAME` |
| `-l`, `--lang c\|c++` | language | `c` |
| `--std N` | C: 99, 11, 17, 23; C++: 11, 14, 17, 20, 23 | 11; 17 |
| `-t`, `--type executable\|library` | kind of project | `executable` |
| `--linking static\|dynamic\|both` | `both` only for a library | `dynamic` |
| `--build make\|cmake\|both` | build files | `both` |
| `--pkg NAME` | uses this pkg-config package; can be repeated | none |
| `-L`, `--license ID` | licence from the list below, upper or lower case, or `none` | `Unlicense` |
| `-a`, `--author NAME` | copyright holder | see [Licences](#licences) |
| `--year YEAR` | year of the copyright | this year |
| `--tests`, `--no-tests` | with or without a first test | with |
| `-o`, `--output DIR` | creates the project in this directory | working directory |
| `--in-place` | uses the working directory itself | new directory |
| `--keep-existing` | with `--in-place`: leaves out files that exist already | error |
| `--git`, `--commit`, `--no-git` | repository; repository with a first commit; neither | `--no-git` |
| `--template DIR` | uses own templates | built-in ones |
| `--print-template DIR` | writes the built-in templates to a new directory | |
| `--config FILE`, `--no-config` | settings file | see below |
| `-n`, `--dry-run` | prints the paths of the files, creates nothing | |
| `-y`, `--yes` | asks nothing | |
| `--list-licenses` | prints identifiers and names of the licences | |
| `-h`, `--help`, `-V`, `--version` | | |

`--option value` and `--option=value` mean the same. After `--` nothing is an option any more.

NAME consists of ASCII letters, digits, `.`, `_`, `-` and spaces, begins with a letter, ends with a
letter or digit and has at most 64 characters. Spaces become `-` in names of files. In sources the
name is lower-case with `_` for every other character (`Weather Station`: `weather_station`), and
with a `_` at the end if it is a keyword or taken by the system headers (`new`: `new_`, `glob`:
`glob_`).

Exit status: 0 done, 1 the project could not be created, 2 wrong use. After a signal the program
ends by this signal. Messages and questions go to the standard error, results to the standard output.

### Existing files

cgen never replaces, changes or follows anything that exists. A new project appears at once, complete
with its git repository, or not at all. An existing directory of this name must be empty. With
`--in-place` every file that is in the way is named and nothing is written, or, with
`--keep-existing`, these files are left as they are. If something fails half way, for example
because the disk is full, everything that was created is removed again.

### Settings file

`$XDG_CONFIG_HOME/cgen/config`, or `~/.config/cgen/config` without this variable, holds defaults:

```text
# my defaults
lang = c++
std = 20
license = MIT
author = Jane Doe
git = commit
```

Keys are `lang`, `std`, `type`, `linking`, `build`, `license`, `author`, `tests` (`yes`, `no`),
`git` (`none`, `init`, `commit`), `template` and `output`. Options win over the file, and in a
terminal the file gives the defaults of the questions. An unknown key or a wrong value is an
error with the number of the line.

## The generated project

An executable with everything:

```text
.gitignore
CMakeLists.txt
LICENSE
Makefile
README.md
src/greeting.cpp
src/greeting.hpp
src/main.cpp
tests/test_greeting.cpp
```

A library with `--type library --linking both --license LGPL-3.0-or-later`, as `--dry-run` shows it:

```text
vector-math/.gitignore
vector-math/CMakeLists.txt
vector-math/LICENSE
vector-math/LICENSE.GPL-3.0
vector-math/Makefile
vector-math/README.md
vector-math/example/main.c
vector-math/include/vector_math/vector_math.h
vector-math/src/vector_math.c
vector-math/tests/test_vector_math.c
```

| | GNU make | CMake |
|---|---|---|
| build | `make` | `cmake -S . -B build && cmake --build build` |
| test | `make check` | `(cd build && ctest)` |
| install | `make install PREFIX=DIR` | `cmake --install build --prefix DIR` |
| uninstall | `make uninstall PREFIX=DIR` | `cmake --build build --target uninstall` |
| AddressSanitizer, UBSan | `make SANITIZE=1` | `-DNAME_SANITIZE=ON` (`NAME`: name in upper case) |
| debug information in extra files | `make SPLIT_DEBUG=1` | `-DNAME_SPLIT_DEBUG=ON` |

- New files below `src/` and new test programs in `tests/` are found without a change of the build
  files. A changed header, flag or compiler leads to a new build of what depends on it.
- `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `CPPFLAGS`, `LDFLAGS`, `LDLIBS` and `DESTDIR` work as usual; the
  flags that the project itself needs stay in place.
- A library is installed with its header, a pkg-config file and, with CMake, a CMake package. A
  shared library has a version in its name and exports only what the header marks for it.
- `--linking static` for an executable means a program that needs no shared library at all.
- Packages of `--pkg` come from pkg-config. If one is missing, the build stops with its name.

## Licences

`cgen --list-licenses` prints the list that is shown in the session above. The file `LICENSE` holds
the complete text, with year and holder where the text has a place for them; for the LGPL,
`LICENSE.GPL-3.0` holds the GPL that it refers to. Every source file begins with an
`SPDX-License-Identifier`. A copyright line in the README names the holder, except for texts that
give the work to the public domain. `none` creates no licence file and no identifiers, and the README
says that all rights are reserved.

The holder comes from `--author`, the settings file, `user.name` of git, or the full name in the user
database, in this order. A licence that needs a holder is refused if there is none. The year is the
one of `--year`, of the variable `SOURCE_DATE_EPOCH`, or of the clock in UTC. Two runs with the same
input give the same bytes. Origin and SHA-256 of the texts are listed in `licenses/SOURCES.txt`.

The generated files are yours: cgen puts no copyright of its own into them.

## Own templates

`cgen --print-template DIR` writes the built-in set as a start. A set is a directory; every file in
it, except below `.git`, becomes a file of the project. Values can be used in names of files and
directories too, but not sections, whose end has a `/`. This set has two files:

```text
$ cat notes/README.md
# {{title|markdown}}

{{#description}}
{{description|markdown}}
{{/description}}
{{^description}}
No description yet.
{{/description}}
$ cat 'notes/{{identifier}}/main.cpp'
{{#cxx}}
int main() { return 0; }
{{/cxx}}
$ cgen "Trial Run" --lang c++ --template notes
Created Trial-Run
$ find Trial-Run -type f
Trial-Run/README.md
Trial-Run/trial_run/main.cpp
$ cat Trial-Run/README.md
# Trial Run

No description yet.
```

| Tag | Meaning |
|---|---|
| `{{name}}` | the value |
| `{{name\|filter}}` | the value, escaped for the language around it; several filters work from left to right |
| `{{#name}}...{{/name}}` | the part is used if the condition is true or the text is not empty; once for every item of a list |
| `{{^name}}...{{/name}}` | the part is used if the condition is false, or the text or list is empty |
| `{{! text }}` | a comment |
| `{{lbrace}}` | the characters `{{` |

A line that holds only one `#`, `^`, `/` or `!` tag disappears completely. A file with nothing but white
space in its result is not created. Of three or more opening braces the last two open the tag, so that
`${{{identifier}}_DIR}` works. Files with a zero byte in the first 8 KiB are copied unchanged. A mistake
is reported with its place, also in a part that is not used:

```text
$ cgen Trial --template broken
cgen: README.md:3:1: unknown value 'nmae'
```

These values can contain any character and need a filter: `title`, `description`, `author`.

| Value | Example | Value | Example |
|---|---|---|---|
| `file_name` | `Weather-Station` | `std` | `17` |
| `identifier` | `weather_station` | `std_option` | `c++17` |
| `macro` | `WEATHER_STATION` | `compiler` | `CXX` |
| `function_prefix` | `weather_station_` | `compiler_flags` | `CXXFLAGS` |
| `macro_prefix` | `WEATHER_STATION_` | `source_suffix`, `header_suffix` | `cpp`, `hpp` |
| `library_file` | `libWeather-Station` | `cmake_language` | `CXX` |
| `link_name` | `Weather-Station` | `cmake_version` | `3.16` |
| `version` | `0.1.0` | `license_id`, `license_name` | `MIT`, `MIT License` |
| `year` | `2026` | `license_text`, `license_extra_text` | contents of the licence files |

Conditions are `c`, `cxx`, `executable`, `library`, `static`, `shared`, `static_program`, `make`, `cmake`,
`tests`, `has_license`, `has_copyright`, `has_packages` and `has_dollar` (title or description contain a
`$`). `packages` is a list; `{{name}}` is the name of the package inside of it.

| Filter | For |
|---|---|
| `markdown` | a line of text in Markdown |
| `c_string` | the inside of a string literal in C and C++ |
| `c_comment` | the inside of a `/* */` or `//` comment |
| `make` | the value of a variable in a Makefile |
| `cmake` | the inside of a quoted argument in CMake |
| `pkgconfig` | a field in a `.pc` file; `$` becomes `${dollar}`, so the file must define `dollar=$` |
| `raw` | no change |

Limits: 1000 files, 1 MiB for one file, 16 MiB for a project, 32 sections or directories inside each
other. Symbolic links and special files in a set are errors.

## Limits

- The built-in templates are made for Linux, GNU make 4.2 or newer or CMake 3.16 or newer (3.21 for
  C17, C23 and C++23), and GCC or Clang. A fully static executable needs the static libraries of the C
  and C++ runtime.
- Title and description have at most 1000 bytes and the copyright holder 200, in UTF-8 and without
  control characters. A project can have 100 packages.
- With make, neither the path of the project nor names of source files may contain spaces.
- Creation is all or nothing for errors and for signals that can be caught. After `kill -9` or a power
  failure a directory `.cgen-...` or, with `--in-place`, a part of the files can be left behind. cgen
  does not wait until the files have reached the disk.
- git uses the name and address of its own configuration. If they are missing, `--commit` is an
  error. Hooks and signatures of the user's configuration are not used for the first commit. Inside an
  existing work tree no repository is created.
- The templates contain no files for continuous integration, and cgen does not add files to a
  project later. There is neither a manual page nor a completion for shells.

## Tests

```sh
cmake -S . -B build
cmake --build build -j4
(cd build && ctest -j4)
```

The tests build, test, install and use generated projects with GCC and, if it is installed, Clang; they
also use pkg-config, gdb and objdump if they are there. The normal selection covers every kind of
project with both build systems. `-DCGEN_FULL_MATRIX=ON` tests every combination and takes several
minutes, `-DCGEN_SANITIZE=ON` builds everything with AddressSanitizer and UndefinedBehaviorSanitizer.

`src/core/` has the logic without files, terminal and processes; `src/app/` has the rest. The built-in
templates are in `templates/`.
