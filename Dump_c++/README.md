# abidump

`abidump` shows what a compiled C++ library still knows about its source code: the names of functions, the tables of
virtual functions and the classes with their base classes. It also compares two versions of a library. It reads ELF files
that follow the Itanium C++ ABI (GCC and Clang on Linux, the BSDs and many embedded systems). It needs no source code and
never runs the file.

## Build

A compiler for C++17 and CMake 3.16 or Meson 0.60 are enough for the program. The tests also need GoogleTest.
On Ubuntu 24.04:

```
sudo apt install g++ cmake libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build
cmake --install build --prefix ~/.local
```

or with Meson (package `meson`):

```
meson setup build
meson compile -C build
meson test -C build
```

`-DBUILD_TESTING=OFF` (CMake) and `-Dtests=disabled` (Meson) leave the tests out. If CMake does not find GoogleTest, it
downloads version 1.14.0.

The program also compiles for Windows with MinGW, but it has not been run there.

## Use

```
abidump FILE symbols [FILTER] [options]    names in the symbol table
abidump FILE vtables [FILTER] [options]    virtual tables and the functions in their slots
abidump FILE classes [FILTER] [options]    classes and their base classes
abidump OLD diff NEW [FILTER] [options]    differences between two versions of a library
```

`FILE` is a program, a shared library, an object file or a static library (`.a`); `-` is standard input.
`abidump --help` lists all options. They may stand anywhere, and `--` ends them, so that a filter can begin with `-`.

Results go to standard output, messages to standard error. The exit status tells how it went:

| Status | Meaning |
|---|---|
| 0 | at least one line of result; `diff`: no difference |
| 1 | the file is fine, but nothing was found; `diff`: there are differences |
| 2 | wrong use, a file that cannot be read, output that cannot be written, `diff` of files for different machines |
| 3 | not an ELF file, damaged, or not supported |

## Virtual tables

An object with virtual functions begins with a hidden pointer to the virtual table of its class: a list with the address of
one function in each slot. A call of a virtual function takes the slot with a fixed number from this list. Who knows the
number can call the function without the header file, and two versions of a library only fit together if the numbers are
the same.

The examples use a small hierarchy, [tests/samples/fleet.h](tests/samples/fleet.h):

```cpp
struct Vehicle {
    virtual ~Vehicle();
    virtual int wheels() const = 0;
    virtual const char *name() const;
    int id = 0;
};
struct Radio {
    virtual ~Radio();
    virtual void tune(double frequency);
    double value = 0;
};
struct Car : Vehicle, Radio {
    ~Car();
    int wheels() const override;
    void tune(double frequency) override;
    virtual void open(int door, bool wide);
};
```

```
$ g++ -O1 -fPIC -shared tests/samples/fleet.cpp -o libfleet.so
$ abidump libfleet.so vtables Car --ids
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

How to read it:

- The number is what a compiler uses for the call: `object->open(1, true)` calls slot 5. Counting starts at 0.
- A virtual destructor has two slots: `[complete]` destroys the object, `[deleting]` also frees its memory.
- A class with several base classes has a table with several parts. An object of `Car` contains a complete `Radio` 16 bytes
  behind its start, with a pointer of its own to the second part. Code that only knows `Radio` uses the numbers of that part.
- A *thunk* is a small piece of code that corrects the address of the object and then calls the real function.

`--details` adds the distance of each slot in bytes, the address of each function and the values in front of the slots:

```
$ abidump libfleet.so vtables '^Car$' --details
VTable for Car:
  Symbol _ZTV3Car at 0x3d98 in .data.rel.ro, 104 bytes
    [-2]     -16  distance to the start of the object: 0
    [-1]      -8  type information: typeinfo for Car
    [0]       +0  0x0000000000001228  Car::~Car() [complete]
    [1]       +8  0x000000000000126A  Car::~Car() [deleting]
    [2]      +16  0x00000000000011D6  Car::wheels() const
    [3]      +24  0x00000000000011BA  Vehicle::name() const
    [4]      +32  0x00000000000011E0  Car::tune(double)
    [5]      +40  0x00000000000011F8  Car::open(int, bool)
  Part for Radio, 16 bytes behind the start of the object:
    [-2]     -16  distance to the start of the object: -16
    [-1]      -8  type information: typeinfo for Car
    [0]       +0  0x0000000000001260  non-virtual thunk to Car::~Car() [complete]
    [1]       +8  0x0000000000001286  non-virtual thunk to Car::~Car() [deleting]
    [2]      +16  0x00000000000011EE  non-virtual thunk to Car::tune(double)
```

Special rows:

| Row | Meaning |
|---|---|
| `(pure virtual)`, `(deleted virtual)` | a function `= 0` or `= delete` |
| `0x4011d0 (no symbol)` | there is a function, but the file does not have its name |
| `NAME (other library)` | the function is not in this file. For an object file this can also mean another object file |
| `(null)` | the slot is zero. Compilers leave a slot empty that no call can use: GCC the destructors of abstract classes, and both the slots of a virtual base class that another part of the object contains. A statically linked program can have it in place of `(pure virtual)` |
| `0x3039 (not an address of this file)` | a number that is no address |

If several symbols have the address of a function, one is chosen: a member of the class of the table before others, functions
before data, C++ names before C names, global before weak before local symbols, shorter names before longer ones, and at last
the order of the alphabet. When the choice is not certain, because a linker or an optimizer has joined functions with the same code,
a message says how many rows are affected. `--aliases` shows the other names, up to 32 for a row.

`--undefined` lists the tables that the file uses but does not contain, `--all` also shows the tables that are only used
while an object is constructed, and the tables of tables (VTT).

With `--details`, a class with virtual base classes has more values in front of the slots: the offsets of these base classes and
the corrections for calls through them. If the file does not tell which of the two a value is, the line names both.

The end of a table comes from the size of its symbol. If that is missing, or if a part could have more empty rows than the
file can prove, a line `Remark:` in the table says so.

## Classes

```
$ abidump libfleet.so classes
Car : Vehicle (offset 0), Radio (offset 16)
Radio
Vehicle
```

The offset is the place of the base class in the object. `virtual`, `not public` (the file does not distinguish `private`
from `protected`) and `other library` are added where they apply. `--tree` shows the bases of the bases, indented. The
information comes from the type information (RTTI), so a library that was compiled with `-fno-rtti` has no classes to show,
and the parts of its virtual tables have no names.

## Symbols

```
$ abidump libfleet.so symbols 'Car::t' --details --show-mangled
0x00000000000011EE          10  function      global  default    .text      _ZThn16_N3Car4tuneEd    non-virtual thunk to Car::tune(double)
0x00000000000011E0          14  function      global  default    .text      _ZN3Car4tuneEd    Car::tune(double)
```

Without options there are only the address and the readable name, in the order of the file. Sections, source files, mapping
marks and entries without a name are left out unless `--all` is given. `--show-mangled` writes the name from the file in front
of a readable one; a name that is not a C++ name appears once. `--details` adds size, kind, binding, visibility and section; `--sort address|name|size` changes the order; `--defined`, `--undefined` and `--exported`
select. In an object file the address is the position in the section. The addresses of Thumb functions are shown without the
lowest bit, which only marks them.

## Two versions of a library

```
$ g++ -O1 -fPIC -shared tests/samples/version_old.cpp -o libnet.so.1
$ g++ -O1 -fPIC -shared tests/samples/version_new.cpp -o libnet.so.2
$ abidump libnet.so.1 diff libnet.so.2 'Task|limits|connect|Stream::'
breaking: net::Stream::flush(): is not exported any more
breaking: net::Task: has other base classes: net::Base (offset 0); before: none
breaking: net::connect(char const*): is not exported any more
breaking: net::limits: has 24 bytes instead of 16
information: net::Stream::open(char const*): is new
information: net::Task: new virtual function in slot 2: net::Task::pause(); classes derived from net::Task in other programs must be compiled again
information: net::Task::pause(): is new
information: net::connect(char const*, int): is new
$ abidump libnet.so.1 diff libnet.so.2 '^net::Stream$'
breaking: net::Stream: net::Stream::close() moved from slot 3 to slot 4
breaking: net::Stream: net::Stream::flush() is gone; it was in slot 4
information: net::Stream: new virtual function in slot 3: net::Stream::open(char const*)
```

*Breaking* differences are those that break programs built with the old version: exported symbols that are gone, virtual
functions in another slot, shorter tables, other base classes, exported objects of another size. `--breaking` shows only
these, and then only these count for the exit status, which makes it useful in a build script.

Two things need a second look. A symbol that is gone may have been weak, as inline functions and templates are; a program that
was compiled with the definition in the header has a copy of its own, but one that relied on `extern template` does not. The
line says that the symbol was weak. And if functions with the same code share an address, a slot counts as
changed only if none of them fits.

**No difference does not prove that two versions are compatible.** The size of a class, the meaning of a function and
everything that is inline are not visible in a file. Not compared are symbol versions, classes in unnamed namespaces
and in static functions, and the marks of the linker (`_init`, `_end`, ...). Tables that are not exported are compared too, with a remark.

## Filters

A filter is a regular expression in the syntax of ECMAScript that is searched for anywhere in the name. Upper and lower case
are different; with `-i` the letters A to Z are the same as a to z. `-F` takes the filter as plain text. `symbols` looks at the readable and
at the mangled name, the other commands at the name of the class (`diff`: the subject of the difference).

The time for a filter is proportional to the length of the name, whatever the expression looks like. The exceptions are
references (`\1`) and look-ahead (`(?=...)`): their work is limited, and names for which it is not enough are left out with a
message.

## JSON

`--json` writes one document with everything that `--details` shows.

```
$ abidump libfleet.so symbols '^Car::open' --json
{
  "program": "abidump",
  "version": "1.0.0",
  "command": "symbols",
  "files": [
    {
      "file": "libfleet.so",
      "format": "x86-64 shared library or position independent program, 64 bit, little-endian",
      "table": "full",
      "symbols": [
        {
          "address": "0x11f8",
          "size": 13,
          "kind": "function",
          "binding": "global",
          "visibility": "default",
          "section": ".text",
          "name": "Car::open(int, bool)",
          "mangled": "_ZN3Car4openEib"
        }
      ]
    }
  ]
}
```

- `files` has one entry for a file and one for each member of a static library. For a file or member that is damaged or no
  ELF file, the entry has only `file` and `error`. If the file cannot be opened, if a static library itself is damaged and if `diff`
  cannot read one of its files, there is no document, only the message and the exit status.
- `vtables`: `class`, `mangled`, `kind` (`vtable`, `construction vtable`, `vtt`), `address`, `section`, `size`, `remarks` and
  `parts`. A part has `offset`, `base` (null for the first part and if it is not known), `front` (the values in front of the
  slots: `distance`, `kind` and `value` or `text`) and `rows`. A row has `row`, `distance`, `kind` (`function`,
  `pure virtual`, `deleted virtual`, `no symbol`, `null`, `number`) and `address`, a row with a symbol also `name`, `mangled` and
  `other_library`. Where they apply there are `destructor` (`complete` or `deleting`), `shares_address` (the name is one of
  several), `aliases` (with `--aliases`), `section` (of the function, in object files), `value` (of a number) and `addend`
  (distance to the symbol). The rows of a `vtt` are the pointers of the table. With `--undefined` the tables that are only used
  are in `other_libraries`.
- `classes`: `name`, `mangled` and `bases`; a base has `name`, `mangled`, `offset` (null if it is not known), `virtual`,
  `public`, `other_library` and, with `--tree`, `bases`.
- `diff`: `comparison` with `old`, `new` and `differences`; each has `breaking`, `kind`, `subject`, `mangled` and `text`.

Addresses are texts, because many readers of JSON cannot store numbers of 64 bits. Bytes that are not UTF-8 are
written as `\xHH`.

## Files and machines

The same source gives the same tables for programs, shared libraries, position independent programs and object files, for
relocations with and without addends and in the packed form (`-z pack-relative-relocs`), in both byte orders, with or
without section headers.

| Machine | Symbols | Tables and classes |
|---|---|---|
| x86-64 (with x32), x86, AArch64, ARM, RISC-V (32 and 64 bit), PowerPC 64 | yes | yes |
| all others | yes | only in files that need no relocations; otherwise a message names the machine |

A stripped library has only its exported symbols. Tables that it does not export have no symbol and cannot be found; a message
reminds of that. Classes are found if they have a symbol, or if a table or a derived class leads to them. A stripped program exports nothing, so only the names that it takes from other
libraries are left.

Not supported, with a message: thin archives, the packed relocations of Android, the compressed relocations of LLVM (CREL), tables with distances instead of addresses
(`-fexperimental-relative-c++-abi-vtables`), and the results of `gcc -flto -c` and `clang -flto -c`, which contain no tables
until they are linked. ELF is the only format; PE and Mach-O files are refused.

## Damaged and hostile files

Every number from a file is checked before it is used. A damaged file gives a message with the place:

```
$ head -c 10000 libfleet.so > half.so
$ abidump half.so symbols
abidump: half.so: the first section header ends at 0x3a38, but the file has only 0x2710 bytes
```

If only a name, a table or a class is damaged, the rest is shown and the exit status is 3. A small file can be made to describe
an enormous result, for example one name of a megabyte in each of a million slots. The work and the length of the result are
limited: such a file gives a message, and a tree of classes is cut. Control characters in names are written as `\xHH`, so a
file cannot send commands to the terminal.

The C++ runtime makes the names readable (`abi::__cxa_demangle`). Two things are added. Only names that begin with `_Z` are
given to it, because it also accepts the codes of types and would call a C function `f` `float`. And it has no limits: a name
of 400 characters can stand for a text that fills the memory, and a very long one overflows the stack. So `abidump` first
calculates how long the text can become. Names for which this is short are translated directly, the others in a second
process with limits for time and memory. A name whose readable form has more than 1 MiB or needs too much time is shown as it is in
the file, with a message. The same happens to names that the installed runtime refuses, because it does not know them yet or
because they are too long (GCC's runtime stops at about 1000 characters), and on Windows, where there is no second process, to all names that could become very long.

## How it is built

`src/core` works on bytes in memory and knows neither files nor the terminal. `elf_file` checks the structure of a file,
`loaded_image` applies the relocations as the loader or the linker would do it, `symbol_index` finds the name for an address,
`class_catalog` reads the type information, `virtual_tables` divides a table into its parts, and the `*_report` files write
the results. `src/app` contains the command line and the access to files.

## Tests

`ctest` or `meson test` run two programs. `unit_tests` writes files for all machines byte by byte, without a compiler, and
checks the library with them, also with files that are cut off at each byte or changed at random. `system_tests` runs the finished
program with files that the build makes with the compilers it finds: `g++` and `clang++`, with `ld.lld` for other machines.
The tables are compared with the layouts that both compilers print themselves (`-fdump-lang-class`, `-fdump-vtable-layouts`),
the names with `nm`, and the offsets with a program that measures its own objects. What needs a tool that is not installed is
skipped with the reason; the packages `clang`, `lld` and `binutils` make the set complete.
