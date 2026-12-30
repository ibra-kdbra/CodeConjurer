# hailstone

Take a positive whole number n. If it is even, halve it; if it is odd, triple it and add 1. Repeat with the result.
Lothar Collatz asked whether every start ends up at 1. The numbers go up and down like hailstones in a cloud, no
exception has ever been found, and nobody has proved that there is none.

hailstone shows these sequences for numbers of any size, from 1 to numbers with a hundred thousand digits, and searches
ranges of starts for the longest sequences and the highest values. It is a command line program and a C++17 library, with
its own arithmetic for large integers.

```console
$ hailstone seq 27 --head 4 --tail 3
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

## Build

Needed are CMake 3.16 or newer, GCC or Clang on a 64-bit POSIX system, and for the tests GoogleTest and python3. Tested
with GCC 13.3 and Clang 18.1 on Ubuntu 24.04.

```sh
sudo apt install cmake g++ libgtest-dev python3
cmake -S . -B build
cmake --build build -j2
ctest --test-dir build --output-on-failure
cmake --install build --prefix /usr/local
```

Before version 3.20, CMake's `ctest` ignores `--test-dir` and finds no tests: run `ctest --output-on-failure` inside of
`build` there. If GoogleTest is missing, version 1.14.0 is downloaded; without python3 one test is shown as skipped.
Options: `BUILD_TESTING` and `HAILSTONE_BUILD_BENCHMARK` (both on), and `HAILSTONE_SANITIZE`, for example
`address,undefined` or `thread`.

## Words

- **steps**: how often the rule is applied until 1 is reached for the first time. 27 needs 111 steps, 1 needs none.
- **odd steps, even steps**: how many of them were 3n + 1 and n / 2.
- **peak**: the largest value, the start included. Its **position** is the number of steps before it first appears.
- **stopping time**: the number of steps until a value smaller than the start appears. 1 has none.
- **steps record**: a start that needs more steps than every smaller start. **Peak record**: the same for the peak.

With `--shortcut`, 3n + 1 and the halving that always follows it count as one step. The peak is then the largest value
visited in this way of counting, which can be a smaller one.

## Commands

### seq: one sequence

```console
$ hailstone seq 6
       0  6
       1  3
       2  10
       3  5
       4  16
       5  8
       6  4
       7  2
       8  1

start          6
status         complete
steps          8
odd steps      2
even steps     6
peak           16
peak digits    2
peak position  4
stopping time  1
```

`--head K` and `--tail K` print only the first and the last values, `--summary` only the lower part.

### info: summaries

```console
$ hailstone info 2^127-1 0x1b --shortcut
start          170141183460469231731687303715884105727
rule           shortcut
status         complete
steps          1067
odd steps      593
even steps     474
peak           3930061525912861057173624287137506221892737197425280369698986
peak digits    61
peak position  127
stopping time  468

start          27
rule           shortcut
status         complete
steps          70
odd steps      41
even steps     29
peak           4616
peak digits    4
peak position  45
stopping time  59
$ printf '# two starts\n97\n10^50+1\n' | hailstone info --stdin --format csv
n,status,steps,odd_steps,even_steps,peak,peak_index,stopping_time
97,complete,118,43,75,9232,84,3
100000000000000000000000000000000000000000000000001,complete,1146,379,767,300000000000000000000000000000000000000000000000004,1,3
```

### scan: records in a range

```console
$ hailstone scan 1 1000 --records steps --top 3
scan 1 to 1000, standard rule: complete

steps records
    n  steps    peak
    1      0       1
    2      1       2
    3      7      16
    6      8      16
    7     16      52
    9     19      52
   18     20      52
   25     23      88
   27    111    9232
   54    112    9232
   73    115    9232
   97    118    9232
  129    121    9232
  171    124    9232
  231    127    9232
  313    130    9232
  327    143    9232
  649    144    9232
  703    170  250504
  871    178  190996

most steps, 3 wanted
    n  steps    peak
  871    178  190996
  937    173  250504
  703    170  250504
```

Both ends are included and may have any size. When a range does not begin at 1, "record" means a record within the range,
and the output says so (with `--format csv`, whose columns have no place for it, in a note on standard error):

```console
$ hailstone scan 2^64-2 2^64+3 --records peak
scan 18446744073709551614 to 18446744073709551619, standard rule: complete
the range does not begin at 1: records are compared with smaller starts of this range only

peak records
                     n  steps                             peak
  18446744073709551614    863  2289122546861674989771899392852
  18446744073709551615    863  6867367640585024969315698178560
```

The result does not depend on the number of threads (`--threads`, by default one for each processor). Ctrl-C ends a scan
soon and prints what is certain for the part from FROM on that has been finished. A scan checks numbers. However far it
goes, it proves nothing about the conjecture.

### random: a start with a given number of digits

```console
$ hailstone random 40 --seed 7 --summary
seed           7
start          3487309689372594955804616101746815609346
status         complete
steps          1026
odd steps      346
even steps     680
peak           5230964534058892433706924152620223414020
peak digits    40
peak position  2
stopping time  1
```

Without `--seed` the seed comes from the random source of the operating system. It is always shown, so that a sequence
can be repeated: a seed gives the same start on every machine.

### Short forms

`hailstone s N` is `hailstone seq N`, and `hailstone g D` is `hailstone random D`.

## Numbers

| | |
|---|---|
| `27`, `+27`, `0027` | decimal digits; the sign and leading zeros are dropped |
| `1_000_000` | `_` between two digits |
| `0x1b` | hexadecimal |
| `2^127-1`, `10^50+1`, `3^40` | a power, with or without a number added or subtracted |

Everything else is refused with a reason, also 0, negative numbers, fractions and `1e6`. Numbers with more digits than
`--max-digits` are refused, and a power that is too long is refused before it is calculated.

```console
$ hailstone seq 1e6
hailstone: error: '1e6' uses exponent notation, which is not accepted; write powers as 10^3
$ hailstone seq -- -5
hailstone: error: '-5' is negative; the number must be positive
$ hailstone info 9^999999999
hailstone: error: '9^999999999' has more than 100000 decimal digits, the limit
```

## All options

```console
$ hailstone --help
Usage: hailstone seq N [options]         print the sequence that starts at N
       hailstone info N... [options]     one summary per number
       hailstone scan FROM TO [options]  search a range for record holders
       hailstone random D [options]      sequence of a random number with D digits
       hailstone s N | g D               short forms of seq and random

Numbers: 27, 1_000_000, 0x1b, 2^127-1, 10^50+1

All commands
  --format text|csv|json|jsonl  output format (default text)
  -o, --output FILE             write to FILE instead of standard output
  --max-steps K                 stop after K steps (default 10000000, 0: no limit)
  --max-digits K                stop at values with more than K digits (default 100000, 0: no limit)
  --shortcut                    count 3n+1 and the halving after it as one step
  --quiet                       no notes on standard error
seq and random
  --summary                     only the summary
  --head K, --tail K            only the first, the last K values
  --seed S                      random: choose the number by S, 0 to 2^64-1
info
  --stdin                       read numbers from standard input, one per line
scan
  --records steps|peak|both     which records to list (default both)
  --top K                       also list the K starts with most steps, 1 to 10000
  --threads K                   1 to 256 (default: number of processors)
  --table-mib K                 memory limit for lookup tables, 1 to 4096 MiB (default 64)
  --progress                    show progress on standard error

  --help, --version

Exit codes: 0 complete, 1 internal error, 2 wrong usage or number, 3 stopped by a limit or Ctrl-C,
            4 input or output failure
```

## Output

- `text`, as above.
- `csv`: for `seq` and `random` the columns `index,value`, or the columns of `info` with `--summary`. For `info` the
  columns `n,status,steps,odd_steps,even_steps,peak,peak_index,stopping_time`. For `scan` the columns `kind,n,steps,peak`,
  where kind is `steps`, `peak` or `top`.
- `json`: one document. `jsonl`: one object per line, which suits long sequences.

In JSON, starts, values and peaks are strings, because many programs lose digits of numbers above 2^53. Counts are
numbers, and what is not defined is `null`:

```console
$ hailstone seq 3 --format jsonl
{"index":0,"value":"3"}
{"index":1,"value":"10"}
{"index":2,"value":"5"}
{"index":3,"value":"16"}
{"index":4,"value":"8"}
{"index":5,"value":"4"}
{"index":6,"value":"2"}
{"index":7,"value":"1"}
{"summary":{"n":"3","rule":"standard","status":"complete","steps":7,"odd_steps":2,"even_steps":5,"peak":"16","peak_index":3,"stopping_time":6}}
```

Results go to standard output or to the file given with `-o`; errors and notes go to standard error. A list in `csv` has
no place for the seed of `random`, so there it appears only in a note on standard error.

| Exit code | Meaning |
|---|---|
| 0 | complete |
| 1 | internal error |
| 2 | wrong usage, or something that is not an acceptable number |
| 3 | stopped by a limit or by Ctrl-C; what was found up to then is printed |
| 4 | reading or writing failed, for example because the disk is full |

`info` treats all numbers even if one is wrong, and ends with the highest code. If the reader of a pipe goes away, as in
`hailstone seq 27 | head -1`, the program ends quietly.

## Limits

- Unless told otherwise, a sequence stops after 10 million steps or at a value with more than 100000 digits. `--max-steps`
  and `--max-digits` change this, 0 removes the limit.
- `random` makes numbers with up to `--max-digits` digits, and with up to 10^9 without that limit.
- A scan covers at most 2^63 - 1 starts. Its lookup tables take at most 64 MiB, or what `--table-mib` says.
- The memory in use does not grow with the length of a sequence, except for `--tail`, which keeps what it will print. In a
  scan each thread can hold a list of its own for `--top`: 10000 rows with 256 threads took about 500 MB, with 4 threads
  24 MB.

## Library

```cpp
#include <hailstone/number_text.hpp>
#include <hailstone/scan.hpp>
#include <hailstone/trajectory.hpp>

#include <iostream>

int main() {
    using namespace hailstone;
    Walker walker(6);
    do std::cout << walker.value().to_string() << " ";
    while (walker.advance());
    std::cout << "\n";

    const Summary summary = summarize(parse_start("2^1000-1"));
    std::cout << summary.steps << " steps, peak with " << summary.peak.decimal_length() << " digits\n";

    for (const ScanRow& row : scan(1, 100).steps_records) std::cout << row.n.to_decimal() << ":" << row.steps << " ";
    std::cout << "\n";
}
```

```cmake
find_package(hailstone 1.0 REQUIRED)
target_link_libraries(my_program PRIVATE hailstone::hailstone)
```

It prints:

```text
6 3 10 5 16 8 4 2 1
12157 steps, peak with 478 digits
1:0 2:1 3:7 6:8 7:16 9:19 18:20 25:23 27:111 54:112 73:115 97:118
```

The headers in `include/hailstone` are the documentation. Errors are thrown as `hailstone::Error` with a kind and a text.
There is no global state, and the library neither prints nor opens files. A scan can report its progress and can be
stopped from another thread.

## How it works

- **Large numbers.** `Natural` keeps 64-bit words. The rule is not applied one step at a time: the lowest bits of a number
  decide what the next steps are, so a table leads over many steps with one multiplication, one addition and one shift.
- **Printed sequences** use groups of 18 decimal digits instead. Tripling and halving are as easy there, and nothing has to
  be converted for the output.
- **Scans** work with 64-bit integers, go on with 128 bits when a value does not fit, and with `Natural` after that. Every
  tripling is checked first. Known step counts of small numbers come from a table.
- **Random starts** come from the generator SplitMix64, seeded with S: add 0x9e3779b97f4a7c15 to the state, then let
  z be the state, z = (z xor z >> 30) * 0xbf58476d1ce4e5b9, z = (z xor z >> 27) * 0x94d049bb133111eb, and the result is
  z xor z >> 31, everything modulo 2^64. A number below B is a result modulo B, where results from
  2^64 - (2^64 mod B) on are thrown away. The digits of a start are made in groups from the left: the first group has
  L = (D - 1) mod 18 + 1 digits and is 10^(L-1) plus a number below 9 * 10^(L-1); every other group has 18 digits and is a
  number below 10^18. All numbers with D digits are equally likely, as far as that is possible: a seed of 64 bits can
  only select 2^64 of them.

## Tests

`ctest` runs tests of the library, tests of the program with its exit codes and both output streams, a comparison of the
arithmetic and of whole sequences with Python integers, and a build of a separate project that uses the installed library.
Scans are compared between different numbers of threads and different divisions of a range, and with known records.

## Speed

`hailstone-bench [THREADS]` measures. This is a virtual machine (Intel Xeon, 2.1 GHz) on which nothing else was running:

```text
$ hailstone-bench 4
compiler    GCC 13.3.0
build type  Release
processors  4
threads     up to 4
best of three runs each

scan 1 .. 10^7         1 thread     0.1514 s      66.1 million starts/s
scan 1 .. 10^7         2 threads    0.0927 s     107.9 million starts/s
scan 1 .. 10^7         4 threads    0.0621 s     161.0 million starts/s
scan 10^12 .. + 10^7   1 thread     0.4468 s      22.4 million starts/s
scan 10^12 .. + 10^7   2 threads    0.2462 s      40.6 million starts/s
scan 10^12 .. + 10^7   4 threads    0.1385 s      72.2 million starts/s
scan 2^70 .. + 10^6    1 thread     0.1174 s       8.5 million starts/s
scan 2^70 .. + 10^6    2 threads    0.0634 s      15.8 million starts/s
scan 2^70 .. + 10^6    4 threads    0.0352 s      28.4 million starts/s

  1000 digits, 22752 steps: summarize 0.0001 s (213.6 million steps/s), Walker 0.0024 s (9.4)
 10000 digits, 240522 steps: summarize 0.0022 s (107.0 million steps/s), Walker 0.2007 s (1.2)

100000 digits: to decimal 0.0997 s, from decimal 0.0114 s
```

`summarize` is the function behind `info`, `Walker` the one behind `seq`. Four threads scan about
three times as fast as one. A sequence with a start of 2000 digits, which has 48639
steps and makes 48 MB of text, takes 0.03 to 0.06 seconds of processor time:

```sh
hailstone random 2000 --seed 3 --format csv -o /dev/null
```
