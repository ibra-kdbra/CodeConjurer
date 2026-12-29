# {{title|markdown}}
{{#description}}

{{description|markdown}}
{{/description}}

## Requirements

{{#c}}
- Linux with GCC or Clang that knows C{{std}}
{{/c}}
{{#cxx}}
- Linux with GCC or Clang that knows C++{{std}}
{{/cxx}}
{{#make}}
- GNU Make 4.2 or newer
{{/make}}
{{#cmake}}
- CMake {{cmake_version}} or newer{{#make}}, if you prefer it to make{{/make}}
{{/cmake}}
{{#has_packages}}
- these packages, found with `pkg-config`:{{#packages}} `{{name}}`{{/packages}}
{{/has_packages}}
{{#make}}

## Build{{#cmake}} with make{{/cmake}}

```sh
make
```

{{#executable}}
The program is `out/bin/{{file_name}}`:

```sh
./out/bin/{{file_name}} Ada
```
{{/executable}}
{{#library}}
{{#static}}
The static library is `out/lib/{{library_file}}.a`.
{{/static}}
{{#shared}}
The shared library is `out/lib/{{library_file}}.so`.
{{/shared}}
A small program that uses it is built too:

```sh
./out/bin/example 1 2 6
```
{{/library}}
{{#tests}}

Build and run the tests:

```sh
make check
```
{{/tests}}

Install below a directory of your choice, and remove it again. Without `PREFIX`
this is `/usr/local`; `DESTDIR` is supported too.

```sh
make install PREFIX="$HOME/.local"
make uninstall PREFIX="$HOME/.local"
```

`make SANITIZE=1` builds with AddressSanitizer and UndefinedBehaviorSanitizer,
`make SPLIT_DEBUG=1` moves the debug information to separate files, and
`make clean` removes `out/`. `{{compiler}}`, `{{compiler_flags}}`, `CPPFLAGS`, `LDFLAGS` and `LDLIBS` can be
set on the command line. Give the same settings to `make install`, because other settings
lead to a new build. All files `src/**/*.{{source_suffix}}` are built, also new ones; their
names must not contain spaces.
{{/make}}
{{#cmake}}

## Build{{#make}} with CMake{{/make}}

```sh
cmake -S . -B build
cmake --build build
```

{{#executable}}
The program is `build/bin/{{file_name}}`:

```sh
./build/bin/{{file_name}} Ada
```
{{/executable}}
{{#library}}
{{#static}}
The static library is `build/lib/{{library_file}}.a`.
{{/static}}
{{#shared}}
The shared library is `build/lib/{{library_file}}.so`.
{{/shared}}
A small program that uses it is built too:

```sh
./build/bin/example 1 2 6
```
{{/library}}
{{#tests}}

Run the tests:

```sh
(cd build && ctest --output-on-failure)
```
{{/tests}}

Install below a directory of your choice, and remove it again:

```sh
cmake --install build --prefix "$HOME/.local"
cmake --build build --target uninstall
```

The options `-D{{macro_prefix}}SANITIZE=ON` and `-D{{macro_prefix}}SPLIT_DEBUG=ON` switch on
AddressSanitizer with UndefinedBehaviorSanitizer and separate debug information.
All files `src/**/*.{{source_suffix}}` are built, also new ones: the list is read again at every build.
{{/cmake}}
{{#library}}

## Use

{{#c}}
```c
#include <{{identifier}}/{{identifier}}.h>
```

Compile a program with the installed library:

```
cc program.c $(pkg-config --cflags --libs {{file_name}})
```
{{/c}}
{{#cxx}}
```cpp
#include <{{identifier}}/{{identifier}}.hpp>
```

Compile a program with the installed library:

```
c++ program.cpp $(pkg-config --cflags --libs {{file_name}})
```
{{/cxx}}

If the library is not in a standard place, `PKG_CONFIG_PATH` must contain its directory
`lib/pkgconfig`{{#shared}} and `LD_LIBRARY_PATH` its directory `lib`. After an installation in
`/usr/local`, run `ldconfig` once{{/shared}}.
{{#cmake}}

With CMake, use `find_package({{file_name}})` and the target `{{identifier}}::{{identifier}}`.
{{/cmake}}
{{/library}}

## License

{{#has_copyright}}
Copyright (C) {{year}} {{author|markdown}}

{{/has_copyright}}
{{#has_license}}
{{license_name}}, see [LICENSE](LICENSE){{#license_extra_text}} and [LICENSE.GPL-3.0](LICENSE.GPL-3.0){{/license_extra_text}}.
SPDX identifier: `{{license_id}}`
{{/has_license}}
{{^has_license}}
All rights reserved.
{{/has_license}}
