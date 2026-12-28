# calltrace

`calltrace` starts a program and reports every call of its functions: name, source file and line, and all arguments with
type, name and value. The program is not changed and not linked with anything; it only has to be compiled with debug
information (`-g`).

It helps to understand an unfamiliar program, to find the values that lead to an error, to see the order of calls without
writing output statements, and to count calls. It is not an interactive debugger.

It works on Linux for x86-64, with programs in C and C++ compiled by GCC or Clang.

## Build

Ubuntu 24.04 needs `cmake`, a compiler (`g++` or `clang++`) and `zlib1g-dev`. With `libzstd-dev` the tool also reads debug
information that was compressed with zstd. The tests need `libgtest-dev`; without it CMake downloads GoogleTest 1.14.0.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build     # optional: the tool and its manual page
```

`-DCALLTRACE_BUILD_EXAMPLES=OFF` leaves out the example programs, `-DBUILD_TESTING=OFF` the tests.

## First steps

The commands of this chapter and the next two are run in the directory `examples`, with `calltrace` in the `PATH`.
[`shop.cpp`](examples/shop.cpp) contains three functions in a namespace:

```console
$ g++ -g -Og shop.cpp -o shop
$ calltrace -r ./shop > output.txt
main()   shop.cpp:13
  shop::total(const Item& item = {name = "nail\n5 cm", count = 100, price = 0.05}, float discount = 0.5)   shop.cpp:8
  = 2.5
  shop::print(Kind kind = Kind::tool, const char* text = "nail\n5 cm", double* sum = 0x7fffffffb208 -> 2.5)   shop.cpp:10
  shop::digits(long n = -42, int base = 10)   shop.cpp:9
    shop::digits(long n = 42, int base = 10)   shop.cpp:9
      shop::digits(long n = 4, int base = 10)   shop.cpp:9
      = 1
    = 2
  = 2
= 2
$ cat output.txt
2 nail
5 cm 2.50
```

Every call is one line, indented by its depth on the stack. With `-r` the end of a call is reported, too; `= 2` is the
returned value. The report goes to standard error or to the file given with `-o`, so it does not mix with the output of
the program. The exit status is that of the program, here 2.

Compile with `-g -Og` (GCC) or `-g -O0` (Clang). With more optimization the values are still right, but more calls
disappear because the compiler puts the body of a function in the place of the call, and more arguments are shown as
`(optimized out)`.

Usually only a part of a program is interesting:

```console
$ calltrace -f shop::total -f shop::print --no-types ./shop > output.txt
shop::total(item = {name = "nail\n5 cm", count = 100, price = 0.05}, discount = 0.5)   shop.cpp:8
shop::print(kind = Kind::tool, text = "nail\n5 cm", sum = 0x7fffffffb208 -> 2.5)   shop.cpp:10
$ calltrace --list -x main ./shop
shop::total   shop.cpp:8
shop::digits   shop.cpp:9
shop::print   shop.cpp:10
$ calltrace -c ./shop > output.txt
   calls  function        file
       3  shop::digits    shop.cpp:9
       1  main            shop.cpp:13
       1  shop::print     shop.cpp:10
       1  shop::total     shop.cpp:8
```

Programs in C++ contain many functions of the standard library. `--file '*.cpp'` or `-x 'std::*'` leaves them out.
[`callback.cpp`](examples/callback.cpp) shows calls that no line of the source makes directly, and a function that is left
by an exception:

```console
$ g++ -g -Og callback.cpp -o callback
$ calltrace -r --file callback.cpp ./callback > output.txt
main()   callback.cpp:28
  sort(int* values = 0x7fffffffb1f4 -> 30, std::size_t count = 3)   callback.cpp:14
    byValue(const void* a = 0x7fffffffb1f8, const void* b = 0x7fffffffb1fc)   callback.cpp:8
    = -1
    byValue(const void* a = 0x7fffffffb1f4, const void* b = 0x7fffffffb1f8)   callback.cpp:8
    = 1
    byValue(const void* a = 0x7fffffffb1f4, const void* b = 0x7fffffffb1fc)   callback.cpp:8
    = 1
  Stock::at(const Stock* this = 0x7fffffffb1b0 -> {names_ = {size = 2, [...]}}, std::size_t index = 1)   callback.cpp:19
  = "hammer"
  Stock::at(const Stock* this = 0x7fffffffb1b0 -> {names_ = {size = 2, [...]}}, std::size_t index = 5)   callback.cpp:19
  = (left by an exception or longjmp)
= 0
```

A pointer does not tell how many elements follow, therefore only one is shown. If another parameter holds the number, the
tool can be told so; `--nesting` shows more levels:

```console
$ calltrace -f sort --pointer-elements values=count ./callback > output.txt
sort(int* values = 0x7fffffffb1f4 -> [30, 10, 20], std::size_t count = 3)   callback.cpp:14
$ calltrace -f Stock::at --nesting 3 --max-calls 1 ./callback > output.txt
Stock::at(const Stock* this = 0x7fffffffb1b0 -> {names_ = {size = 2, ["nail", "hammer"]}}, std::size_t index = 1)   callback.cpp:19
```

Threads and child processes are followed. As soon as there is more than one thread, every line begins with its number,
for example `[4711] `.

```console
$ g++ -g -Og threads.cpp -o threads
$ calltrace -c --file threads.cpp ./threads > output.txt
   calls  function          file
       3  main::{lambda}    threads.cpp:19
       3  squares           threads.cpp:8
       1  inChild           threads.cpp:14
       1  main              threads.cpp:16
```

A program that already runs is traced with `calltrace -p PID` until Ctrl-C is pressed; it then runs on undamaged.

## Values

[`values.cpp`](examples/values.cpp) passes one argument of every kind:

```console
$ g++ -g -O0 values.cpp -o values
$ calltrace --file values.cpp -x main -x twice ./values > output.txt
numbers(short a = -7, unsigned int b = 4000000000, __int128 c = 1267650600228229401496703205376, char d = 65 'A', unsigned char e = 200, bool f = true)   values.cpp:14
fractions(float a = 0.1, double b = 1e+100, long double c = 0.33333333333333333334)   values.cpp:15
names(Kind a = Kind::tool, Kind b = Kind(7), Mode c = read|write)   values.cpp:16
pointers(const char* a = "a \"b\"\n", const char* b = nullptr, int* c = 0x7fffffffb120 -> 7, int* d = 0x10 (not readable), void* e = 0x7fffffffb120, int (*f)(int) = 0x555555555349 <twice>)   values.cpp:17
classes(const Item& a = {name = "nail", count = 5}, Either b = {i = 1065353216 | f = 1}, int (&c)[3] = [1, 2, 3], Node* d = 0x7fffffffb130 -> {value = 1, next = 0x7fffffffb140 -> ...}, int Item::* e = &Item::count)   values.cpp:18
library(const std::string& a = "text", const std::vector<int, std::allocator<int>>& b = {size = 9, [1, 2, 3, 4, 5, 6, 7, 8, ...]})   values.cpp:19
```

| Type | Shown |
|---|---|
| whole numbers | decimal, with the size and sign of the type |
| `char` | number and character; bytes above 127 only as number |
| `bool` | `true`, `false`, or `bool(7)` for anything else in the memory |
| `float`, `double`, `long double` | the shortest number that gives the same value again |
| enumeration | the name; `Kind(7)` without a name; combinations of flags as `read\|write` |
| pointer to characters | the text; the escapes are those of C, and `\x01` always has two digits. `...` follows if it is longer than `--string` |
| other pointers | address and the value there; `nullptr`; `0x10 (not readable)` |
| pointer to a function | address and name |
| reference | the value it refers to |
| structure, class | members with base classes and bit fields; `{...}` below the level given with `--nesting` |
| union | every member, separated by `\|` |
| array | at most `--elements` elements, then `...` |
| `std::string`, `std::string_view` | the text |
| `std::vector`, `list`, `deque`, `set`, `map`, their relatives | number of elements and the first of them |
| `std::array`, `optional`, `unique_ptr`, `shared_ptr` | the contents |
| `char** argv` of `main` | the list of texts |
| what the compiler did not keep | `(optimized out)` |

The containers are those of the GNU standard library; classes of other libraries are shown with all their members. The
values are those at the moment of the call. Control characters are always written as escapes, so that a text from the
program cannot change the terminal.

## Options

```console
$ calltrace --help
Usage: calltrace [OPTIONS] [--] PROGRAM [ARGUMENTS...]
       calltrace [OPTIONS] -p PID

Starts a program and reports every call of its functions with the values of the arguments.
The program must have been compiled with debug information (-g).

Options:
  -o, --output FILE               write the report to FILE instead of standard error
      --json                      write one JSON object per line
  -f, --function PATTERN          only functions whose full name matches; may be repeated
  -x, --exclude PATTERN           leave out functions, also those chosen with -f
      --file PATTERN              only functions from matching source files
      --exclude-file PATTERN      leave out functions from matching source files
  -l, --list                      list the functions that would be traced and do not start the
                                  program
  -r, --return                    report the end of each call with the returned value, too
  -c, --count                     no single calls, but a table with the number of calls at the end
      --time                      with -c: also the time from the start to the end of the calls
  -d, --depth N                   only calls down to this depth; the outermost call has depth 0
      --max-calls N               stop tracing after N calls; the program runs on
      --elements N                highest number of array elements to show (default 8)
      --string N                  highest number of characters of a text to show (default 80)
      --nesting N                 how many levels of members and pointers to follow (default 2)
      --pointer-elements NAME=N   show N elements behind the pointer parameter NAME; N can be the
                                  name of the parameter with the length
  -p, --pid PID                   trace a running program until it ends or Ctrl-C is pressed
      --no-follow                 do not trace child processes
      --libraries                 also functions of shared libraries that have debug information
      --aslr                      do not switch off the random arrangement of addresses
      --debug-directory DIR       where separate debug files are installed (default /usr/lib/debug)
      --addresses                 show the address of each called function
      --no-types                  leave out the types of the parameters
      --color WHEN                colored text: auto, always or never (default auto)
  -h, --help                      show this text
      --version                   show the version

In a pattern * stands for any text and ? for one character; it must match the whole name.

Exit status: that of the program; 128+N if signal N has ended it; 125 if calltrace itself failed;
126 if the program cannot be executed; 127 if it was not found.
```

A name in a pattern is the full one without a parameter list: `shop::total`, `Stack<int>::push`, `main::{lambda}`. The
pattern of `--file` is compared with the name as shown, with the last part of it, and with the full path. If a pattern
matches nothing, there is a warning.

`--time` measures the time between start and end of the calls. It includes the work of the tracer and is only useful for
comparison. Calls inside of a call of the same function are not counted twice.

## JSON

With `--json` every line is one object. `event` is `call`, `return`, `signal` or `exit`; with `--list` it is `function` and
with `--count` it is `count`.

```console
$ calltrace --json -r -f shop::total -f shop::digits --max-calls 1 ./shop > output.txt
{"event":"call","pid":4711,"tid":4711,"depth":0,"function":"shop::total","file":"shop.cpp","line":8,"args":[{"name":"item","type":"const Item&","value":{"name":"nail\n5 cm","count":100,"price":0.05}},{"name":"discount","type":"float","value":0.5}]}
{"event":"exit","pid":4711,"tid":4711,"status":2}
```

- Whole numbers beyond 2^53 - 1, `long double` numbers that a `double` cannot hold, and `inf` and `nan` are written as text.
- A complete text in UTF-8 is a string. Otherwise it is an object: `{"text":"…","truncated":true}` if it was cut,
  `{"hex":"61ff"}` with all bytes if it is not UTF-8, and `"readable":false` if it leads into unreadable memory.
- A character is its number. Names of enumerators are strings. A null pointer is `null`; every other pointer is
  `{"address":"0x…","value":…}`, with `"function"` for a function and `"readable":false` if the address is wrong.
- Structures and unions are objects. Members without a name are called `(anonymous)`; if a name occurs twice, the second one
  gets `#2` behind it. Containers are `{"size":9,"elements":[…]}`, arrays that were cut `{"elements":[…],"truncated":true}`.
- `"..."` stands for a value below the nesting limit, `{"optimized_out":true}` for one that the compiler did not keep.
- A call that was left by an exception or `longjmp` has `"left":true` in place of a value.
- `"also":[…]` names the other functions if the linker has merged several into one.

## Exit status

| Status | Meaning |
|---|---|
| status of the program | it ended normally |
| 128 + N | signal N has ended it |
| 125 | `calltrace` itself failed: wrong use, no debug information, tracing not allowed, report not written |
| 126 | the program was found but cannot be executed |
| 127 | the program was not found |

With `--list` and `-p` the status is 0 for success.

## Permissions

Tracing uses the system call `ptrace`. In a container it is often forbidden; `docker run` needs `--cap-add=SYS_PTRACE`.
Where `/proc/sys/kernel/yama/ptrace_scope` is 1, as on Ubuntu, programs can be started under the tool without further
rights, but `-p` needs root. Programs with the set-user-ID bit run without the additional rights while they are traced, and
the tool says so.

## How it works

**Debug information.** `-g` lets the compiler write a description of the source next to the machine code, in the format
DWARF. It says where every function begins, in which file and line it stands, and which parameters it has. A type is a tree:
`const Item&` is a reference to a constant to a structure with three members, and each member has an offset and a type of its
own. The code in `src/dwarf` reads versions 4 and 5, also if they are compressed, stored in separate files or produced by link
time optimization. The files are not trusted: every offset is checked, and every chain has a limit.

**Breakpoints.** The tool starts the program as its child, stopped before its first instruction. Then it replaces the first
byte of every selected function by `0xcc`, the instruction `int3`. When the program arrives there, the processor raises an
exception, the system stops the thread, and the tool is told. Functions that are not selected keep their code and run at
full speed.

**Registers and calling convention.** At this moment nothing of the function has been executed, so the arguments are exactly
where the caller has put them. The System V calling convention says where that is: the first six whole numbers and pointers
in `rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`, the first eight floating point numbers in `xmm0` to `xmm7`, the rest on the stack
behind the return address. Small structures are divided into pieces of eight bytes, each in the kind of register that fits its
members; objects with a copy constructor are passed by address; and a function with a large result gets the address of its
place as a hidden first argument, which moves all others by one. `src/values/calling_convention.cpp` contains these rules.
Reading the arguments a few instructions later, from the places that the debug information gives, would be too late: the
function may already have changed them.

**Going on.** The instruction under the breakpoint still has to be executed. The simple way is to put the original byte back,
let the processor execute one instruction (single step), and insert the breakpoint again. But in between another thread could
run past the place unnoticed. So the tool carries out common instructions such as `push %rbp` itself, by changing the
registers and the stack like the processor would. Others are executed in a copy, in the space of the start code of the
program that is not needed any more. Only if neither is possible are all threads stopped for one step.

**Returns.** The return address is on top of the stack when a function begins. With `-r` a second breakpoint is set there. When it
is reached, the stack pointer tells which of the active calls has ended, also in a recursion.

**Depth.** Exceptions, `longjmp` and optimized jumps end calls without a return. The tool therefore does not count, but goes up
the real stack with the same tables that the C++ runtime uses for exceptions (`.eh_frame`), until it finds a call it knows.

## Limits

- A call that the compiler has replaced by the body of the function, or has removed, does not exist and is not reported.
  The same is true for the rest of a function that the compiler has split off (names ending in `.part.0`), and for a
  coroutine only its start is reported, not that it goes on later.
- Clang does not pass arguments that the function never uses, and sometimes gives no place for others. They are shown as
  `(optimized out)`. So are results of functions whose parameters or results the compiler has changed.
- The number of elements behind a pointer is unknown, see `--pointer-elements`.
- In `if (setjmp(place) == 0) f();` a `longjmp` out of `f` that lands directly behind this call cannot be told from a return of
  `f`; the report then contains a result that does not exist.
- Arguments of the types `__m256` and `__m512` are expected in registers, as functions compiled for AVX pass them.
- If only one register is left for an `__int128`, Clang uses the following places in its own way. The tool follows
  version 18; versions before that can differ, and then this argument and those behind it are shown wrong.
- If the tool is killed with SIGKILL, a program that it has started is ended with it, but one that was traced with `-p` keeps its
  breakpoints and ends at the next one.
- A program that is already observed by a debugger or by `strace` cannot be traced.
- Programs for 32 bits, and other processors than x86-64, are not supported.

Each call costs two changes between the program and the tool, with `-r` four. A program that did nothing but call a function
with two whole numbers 100000 times needed 0.01 s alone, 1.4 to 2.2 s under `calltrace -o FILE -f add`, 2.3 to 4.2 s with `-r`
and 1.2 to 1.5 s with `-c`: 12 to 42 microseconds for each call. With `-f main` it needed 0.02 s. A program with 50000 functions,
all selected, needed 0.4 to 0.8 s from the start to the end. The computer had 4 virtual cores of 2.1 GHz, on which other
programs were running; the lower numbers are those of the quieter moments.

## Tests

```sh
cd build && ctest
```

The tests compile small programs with every compiler they find (`g++`, `clang++`), trace them, and compare the complete
report. Programs of 500 functions with random parameters, compiled by each compiler with `-O0`, `-O2` and `-O3`, print their
own arguments, and the report must say the same; if `gdb` is installed, its view of the arguments is compared, too. Damaged
programs and debug information must give a message and never a crash. The examples of this file are run and compared as well. Where tracing is not permitted, the tests that
need it are skipped with a message.

## Source

| Directory | Contents |
|---|---|
| `src/binary` | bounds-checked reading of ELF files |
| `src/dwarf` | debug information: functions, names, types, places of values, the way up the stack |
| `src/values` | types, the calling convention, reading and writing values |
| `src/trace` | the observed processes, breakpoints, single instructions |
| `src/report` | selection of functions; text, JSON and table |
| `src/cli` | options, search for the program |
| `tests/unit` | tests without a program |
| `tests/traced` | tests that run programs |

Another processor would need a replacement for `src/values/registers.h` and `src/values/calling_convention.cpp` (where
arguments and results are), `src/trace/instruction.cpp` (single instructions), the parts of `src/trace/tracer.cpp` that
read and change registers, and the check of the file type in `src/binary/elf_file.cpp`.
