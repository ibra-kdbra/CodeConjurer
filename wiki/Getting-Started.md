How to build, test and run the projects.

## With the tool of the repository

`./conjure` knows every project, the packages it needs, and its tests. It needs only Python 3. The package names are those of Ubuntu 24.04, where everything is tested.

```bash
git clone https://github.com/ibra-kdbra/CodeConjurer.git
cd CodeConjurer

./conjure list                                     # all projects by category
./conjure info Chess_Engine                        # packages and programs of one project
sudo apt install $(./conjure deps Chess_Engine)    # install what it needs
./conjure test Chess_Engine                        # build it and run its tests
./conjure run Chess_Engine chess_uci               # run it
```

Useful options of `build` and `test`:

| Option | Meaning |
|--------|---------|
| `--all`, `--category engines` | several projects at once |
| `--compiler gcc` or `clang` | choose the compiler |
| `--debug` | debug build |
| `--sanitize address,undefined` | find memory errors and undefined behaviour |
| `--parallel 4` | handle four projects at the same time |

Everything is built in `build/<project>/`, so the project directories stay clean. When something fails, the end of the log is printed together with the packages the project needs.

## Without the tool

Every project is independent, and its README explains how to build it. Most use CMake:

```bash
cd Collatz
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local      # optional
```

A few small ones have only a Makefile: `make` and `make check`.

## Other systems

The projects are developed and tested on Linux with GCC and Clang. Each README says what is known about other systems. The packages have other names there: `./conjure info <project>` shows which libraries to look for.

## If it does not work

| Message | What to do |
|---|---|
| `CMake 3.16 or higher is required` | install a newer CMake, for example with `pip install cmake` |
| a library is not found | `sudo apt install $(./conjure deps <project>)`; a window is optional in many projects, and CMake says what it leaves out |
| the compiler does not know `-std=c++20` | GCC 11 or Clang 14 and newer are safe choices |
| a program says that there is no display | it needs a desktop; over a network connection use `ssh -X`, or its commands for the terminal |
| something else | look for it in the [issues](https://github.com/ibra-kdbra/CodeConjurer/issues), or [report it](https://github.com/ibra-kdbra/CodeConjurer/issues/new?template=bug_report.md) with the output |
