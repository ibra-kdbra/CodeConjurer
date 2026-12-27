# nodewise

nodewise calculates electric circuits. A circuit is a text file, or a drawing made in the editor, or an object built in
C++; the result is the voltage, current and power of every part. It is a C++17 library (`nodewise`), a command line
program (`nodewise`) and, if SDL2 is there, a small graphical editor (`nodewise-editor`).

It solves any network of resistors, capacitors, inductors, ideal wires, diodes, independent sources and the four kinds of
controlled sources, whatever its shape. There are four analyses: operating point, DC sweep, AC and transient. A circuit
without a solution gets a reason that names the parts or nodes concerned.

```console
$ printf 'V1 a 0 12\nR1 a m 2\nR2 m 0 4\n' | nodewise -
operating point
node         voltage
a               12 V
m                8 V

part         voltage         current           power
V1              12 V            -2 A           -24 W
R1               4 V             2 A             8 W
R2               8 V             2 A            16 W

power: 24 W delivered, 24 W absorbed
```

## Build

Needed are CMake 3.16 or newer, a C++17 compiler whose library reads floating point numbers with `std::from_chars` (that
of GCC does since version 11), and a POSIX system. Tested with GCC 13.3 and Clang 18.1 on Ubuntu 24.04. The tests use
GoogleTest, the editor SDL2:

```sh
sudo apt install cmake g++ libgtest-dev libsdl2-dev
cmake -S . -B build
cmake --build build -j2
ctest --test-dir build --output-on-failure
cmake --install build --prefix /usr/local
```

Before version 3.20, CMake's `ctest` ignores `--test-dir` and finds no tests: run `ctest --output-on-failure` inside of
`build` there. Without GoogleTest, version 1.14.0 is downloaded. Without SDL2 the editor is left out and CMake says so.
Options: `BUILD_TESTING`, `NODEWISE_BUILD_EDITOR` and `NODEWISE_BUILD_BENCHMARK` (all on), and `NODEWISE_SANITIZE`, for
example `address,undefined` or `thread`.

## Signs and units

Every part has a first and a second node, in the order in which they are written.

- Its voltage is v(first) - v(second).
- Its current is positive when it flows from the first node *through the part* to the second.
- Its power is voltage times current: what the part absorbs. A battery that delivers energy has a negative power, and a
  negative current. The powers of all parts add up to 0.

That is why V1 above shows -2 A. For the controlled sources all of this is about the output pair; the sensing pair carries
no current. Everything is in SI units, temperatures are in degrees Celsius. Node `0`, also called `gnd`, is the reference
with 0 V, and every circuit needs it.

## Three examples

The files are in `examples/`.

### A bridge

```console
$ cat examples/bridge.net
.title Wheatstone bridge out of balance
* The bridge resistor Rm carries a current unless R1/R3 equals R2/R4.
V1 a 0 10
R1 a x 1
R2 a y 2
R3 x 0 3
R4 y 0 4
Rm x y 5
* Where the editor draws the parts.
.place V1 0 0 0 2
.place R1 2 0 2 1
.place R2 4 0 4 1
.place R3 2 1 2 2
.place R4 4 1 4 2
.place Rm 2 1 4 1
$ nodewise examples/bridge.net
Wheatstone bridge out of balance

operating point
node         voltage
a               10 V
x          7.41176 V
y          6.82353 V

part         voltage         current           power
V1              10 V      -4.17647 A      -41.7647 W
R1         2.58824 V       2.58824 A       6.69896 W
R2         3.17647 V       1.58824 A       5.04498 W
R3         7.41176 V       2.47059 A       18.3114 W
R4         6.82353 V       1.70588 A       11.6401 W
Rm        588.235 mV      117.647 mA      69.2042 mW

power: 41.7647 W delivered, 41.7647 W absorbed
```

By hand: v(x) = 126/17 V, v(y) = 116/17 V, and 2/17 A flow through `Rm`.

### Charging a capacitor

One file with two analyses: the step response over time, starting with an empty capacitor (`uic` and `ic=0`), and the
frequency response.

```console
$ cat examples/rc_step.net
.title RC low-pass: step response and frequency response
.param r = 1k
.param c = 1uF
V1 in 0 dc 5 ac 1
R1 in out {r}
C1 out 0 {c} ic=0
.tran 1ms 5ms uic
.ac dec 1 1.591549431Hz 15915.49431Hz
.print v(out) i(R1)
$ nodewise examples/rc_step.net
RC low-pass: step response and frequency response

transient analysis
          time          v(out)           i(R1)
           0 s             0 V            5 mA
          1 ms       3.16145 V      1.83855 mA
          2 ms       4.32418 V      675.816 uA
          3 ms       4.75159 V      248.411 uA
          4 ms       4.90869 V      91.3092 uA
          5 ms       4.96644 V       33.563 uA

ac analysis
     frequency     mag(v(out))      db(v(out))   phase(v(out))      mag(i(R1))       db(i(R1))    phase(i(R1))
    1.59155 Hz       999.95 mV  -0.000434273 dB   -0.572939 deg       9.9995 uA         -100 dB     89.4271 deg
    15.9155 Hz      995.037 mV   -0.0432137 dB    -5.71059 deg      99.5037 uA     -80.0432 dB     84.2894 deg
    159.155 Hz      707.107 mV      -3.0103 dB         -45 deg      707.107 uA     -63.0103 dB          45 deg
   1.59155 kHz      99.5037 mV     -20.0432 dB    -84.2894 deg      995.037 uA     -60.0432 dB     5.71059 deg
   15.9155 kHz       9.9995 mV     -40.0004 dB    -89.4271 deg       999.95 uA     -60.0004 dB    0.572939 deg
```

The exact value after 1 ms is 5 V * (1 - 1/e) = 3.16060 V. The step length is chosen so that the error stays in the region
of `reltol`; with smaller tolerances the result comes closer:

```console
$ (cat examples/rc_step.net; echo '.options reltol=1e-7 vntol=1e-10') | nodewise --precision 9 - | head -7
RC low-pass: step response and frequency response

transient analysis
             time             v(out)              i(R1)
              0 s                0 V               5 mA
             1 ms       3.16060469 V      1.83939531 mA
             2 ms        4.3233265 V      676.673504 uA
```

### The characteristic of a diode

```console
$ cat examples/diode_sweep.net
.title Characteristic of a diode behind a 1 kohm resistor
.model small d(is=2.5n n=1.8 rs=0.6)
V1 in 0 0
R1 in a 1kohm
D1 a 0 small
.dc V1 -1 5 1
.print v(a) i(D1) p(D1)
$ nodewise --format csv examples/diode_sweep.net
V1,v(a),i(D1),p(D1)
-1,-0.999997,-2.501e-09,2.50099e-09
0,0,0,0
1,0.56234,0.00043766,0.000246114
2,0.616491,0.00138351,0.000852921
3,0.641901,0.0023581,0.00151367
4,0.658716,0.00334128,0.00220096
5,0.671362,0.00432864,0.00290608
```

## The program

```console
$ nodewise --help
Usage: nodewise [options] FILE
Calculates the electric circuit described in the netlist FILE; '-' means standard input.

  --check               read and check the circuit without calculating anything
  --op                  operating point, in addition to the analyses in the file
  --format FORMAT       text (default), csv or json
  -o, --output FILE     write the results to FILE, which appears only after success
  --precision N         significant digits, 3 to 17 (default 6)
  --max-nodes N         refuse circuits with more nodes (default 5000)
  --max-parts N         refuse circuits with more parts (default 100000)
  --max-line N          refuse lines with more bytes (default 1048576)
  --max-rows N          refuse analyses with more rows of output (default 10000000)
  --quiet               do not print warnings
  --help, --version

A file without .op, .dc, .ac and .tran gets an operating point.
Exit codes: 0 success, 1 the circuit has no solution, 2 wrong usage, 3 error in the netlist,
            4 input or output failure
```

Results go to standard output and messages to standard error.

- `text` shows aligned tables with engineering prefixes. `m` is milli and `M` is mega there, `u` is micro.
- `csv` writes one header line for each analysis and plain numbers in SI units; an empty line separates analyses.
- `json` writes one object with `title`, `warnings` and `analyses`. Each analysis has `type`, `columns`, `units` and
  `rows`; an operating point without `.print` also has `parts` and `power`. If an analysis fails there is a member
  `error` with the reason, after the results of the analyses before it.

Not-a-number and infinity never appear in a result; the run fails instead. The one exception is the level of an output
that is exactly 0, which has no value in dB: `-` in `text`, an empty field in `csv`, `null` in `json`.

An error in a netlist is shown with its place. All errors of a file are reported at once, up to 20.

```console
$ printf 'V1 a 0 12\nR1 a b -5\nR1 b 0 10x\n' | nodewise -
<stdin>:2:8: error: resistance must be greater than 0, got -5
R1 a b -5
       ^
<stdin>:3:8: error: '10x' is not a number: 'x' is not a known unit
R1 b 0 10x
       ^
$ printf 'V1 a 0 12\nV2 a 0 5\nR1 a 0 1\n' | nodewise -
<stdin>: error: .op: 'V1' and 'V2' form a loop without resistance, in which the current is not determined
```

| Exit code | Meaning |
|---|---|
| 0 | success |
| 1 | the circuit has no solution, or the calculation did not converge |
| 2 | wrong usage |
| 3 | error in the netlist, or a limit was exceeded |
| 4 | a file cannot be read or written; also a full disk and a closed pipe |

## Netlist reference

The format resembles that of the SPICE family but is defined here alone. Lines are UTF-8 and end with LF or CRLF.

- A line that begins with `*` is a comment, and so is everything after `;` or `#`.
- A line that begins with `+` continues the one before.
- Upper and lower case mean the same everywhere. Results show the spelling of the first use.
- Names have at most 64 characters out of letters, digits and `_ + - . : / $ [ ]`. The first letter of a part's name is
  its kind. Part names are unique.
- The order of the lines does not matter, except that `.end` stops the reading.

| Part | Line | Value |
|---|---|---|
| resistor | `R1 a b 4.7k` | ohm, greater than 0 |
| capacitor | `C1 a b 100nF ic=5` | farad; `ic` is the voltage at the start, for `uic` |
| inductor | `L1 a b 1mH ic=0.1` | henry; `ic` is the current at the start |
| ideal wire | `W1 a b` | none; 0 V, and the current is reported |
| diode | `D1 anode cathode model` | the name of a `.model`, or nothing for the default |
| voltage source | `V1 plus minus 12` | volt, see below |
| current source | `I1 a b 5mA` | ampere, flowing from a through the source to b |
| voltage controlled voltage source | `E1 a b c d 10` | v(a,b) = 10 * v(c,d) |
| voltage controlled current source | `G1 a b c d 1m` | i(G1) = 1 mS * v(c,d) |
| current controlled current source | `F1 a b V1 100` | i(F1) = 100 * i(V1) |
| current controlled voltage source | `H1 a b V1 50` | v(a,b) = 50 ohm * i(V1) |

The current that controls F and H can be that of any V, W, L, E or H.

**Numbers** are written as `5`, `-3.3`, `.5`, `1e-6` or `4.7k`. Suffixes are `t` 1e12, `g` 1e9, `meg` 1e6, `k` 1e3,
`m` 1e-3, `u` or `µ` 1e-6, `n` 1e-9, `p` 1e-12 and `f` 1e-15. A unit may follow and is ignored: `ohm`, `ohms`, `v`, `a`,
`f`, `h`, `hz`, `s`, `w`, `deg`. Because case does not matter, `5M` is 5 milli; mega is `meg`. The program warns about `M`
at resistances and frequencies, and about a capacitance such as `1F`, which is one femtofarad.

**Sources** have a DC value, an AC magnitude with an optional phase in degrees, and a waveform for `.tran`, each of them
optional, in this order: `V1 a 0 dc 5 ac 1 90 sin(0 1 50)`. The word `dc` can be left out. A transient analysis uses the
waveform, or the DC value if there is none. The other analyses use the DC value, or the waveform at time 0 if there is none.

| Waveform | Meaning |
|---|---|
| `sin(offset amplitude frequency delay damping phase)` | offset + amplitude * sin(2 pi * frequency * t + phase) * exp(-damping * t), where t begins after the delay |
| `pulse(low high delay rise fall width period)` | without a width it stays high, without a period it comes once |
| `exp(low high delay1 tau1 delay2 tau2)` | approaches high from delay1 on, and low again from delay2 on |
| `pwl(t1 v1 t2 v2 ...)` | straight lines between the points, constant before and after them |

Values at the end can be left out. Rise and fall times and time constants of 0 become the print step of `.tran`.

| Directive | Meaning |
|---|---|
| `.op` | operating point: capacitors are open, inductors are wires |
| `.dc V1 0 5 0.1` | repeats the operating point for values of a V, I or R; a second `name start stop step` is the outer loop |
| `.ac dec 10 1 1meg` | small signals from 1 Hz to 1 MHz with 10 points per decade; also `oct`, or `lin` with the total number |
| `.tran 1u 1m 0 uic` | print step, stop, optionally the first time shown, and `uic` to begin with the `ic` values |
| `.print v(a) v(a,b) i(R1) p(R1)` | the columns of all analyses; without it, all node voltages, and at `.op` also the table of the parts |
| `.model name d(is=1e-14 n=1 rs=0 cjo=0 bv=100 ibv=1e-10)` | a diode; these are the defaults, except that without `bv` there is no breakdown |
| `.param r = 4.7k` | a number for use as `{r}` |
| `.options reltol=1e-3 abstol=1e-12 vntol=1e-6` | relative tolerance, smallest current and voltage that matter |
| `.options gmin=1e-12 itl=100` | conductance in parallel to every diode, limit of iterations |
| `.options method=trap maxstep=1u negr=0` | `trap` or `be` for the transient analysis, its longest step, and 1 to allow negative resistances |
| `.temp 27` | temperature of the diodes |
| `.title Some words` | shown above the results |
| `.place R1 0 0 1 0` | position of both ends in the editor, without influence on results |

Limits: 16 MiB for the file, 1 MiB for a line, 5000 nodes, 100000 parts and 10 million rows of output. All but the first
can be changed with options. A transient analysis takes at most 100 million internal steps, and its stop time must be from
1e-200 to 1e200 s. It is refused at the start if `maxstep` or the corners of the sources alone would need more steps.

## Library

```cpp
#include <nodewise/netlist.hpp>
#include <nodewise/simulate.hpp>

#include <iostream>

int main() {
    nodewise::Circuit circuit;
    circuit.add(nodewise::voltage_source("V1", "in", "0", 12))
        .add(nodewise::resistor("R1", "in", "out", 2))
        .add(nodewise::resistor("R2", "out", "0", 4));
    const nodewise::OperatingPoint point = nodewise::operating_point(circuit);
    std::cout << point.voltage("out") << " V, " << point.current("V1") << " A\n";

    circuit.add(nodewise::voltage_source("V2", "out", "0", 5)).add(nodewise::wire("W1", "out", "0"));
    try {
        nodewise::operating_point(circuit);
    } catch (const nodewise::Error& error) {
        std::cout << error.what() << "\n";
    }
    std::cout << nodewise::write_netlist(circuit);
}
```

```cmake
find_package(nodewise 1.0 REQUIRED)
target_link_libraries(my_program PRIVATE nodewise::nodewise)
```

It prints:

```text
8 V, -2 A
'V2' and 'W1' form a loop without resistance, in which the current is not determined
V1 in 0 dc 12
R1 in out 2
R2 out 0 4
V2 out 0 dc 5
W1 out 0
.end
```

The headers in `include/nodewise` are the documentation. `read_netlist()` returns a circuit or a list of messages with
line and column. `dc_sweep()`, `ac_sweep()` and `transient()` return a table, or hand over the rows one by one. Every
failure is an `Error` with a kind, the names concerned and a text. The library prints nothing and has no global state. An
analysis takes a constant circuit and does not change it; several threads can use the same circuit at once.

## Editor

```sh
nodewise-editor examples/bridge.net
```

Choose a kind of part at the left edge or with its key, then drag from one point of the grid to its neighbour. Every
change is solved at once. The voltages stand at the points; the part under the pointer, or else the selected one, shows
its voltage, current and power with their signs, and an arrow for the direction of the current. If there is no solution the
parts concerned turn red and the reason appears below.

| | |
|---|---|
| `S` `X` | select, erase |
| `R` `V` `I` `C` `L` `D` `W` | place a part |
| `Enter` | change the value of the selected part; numbers as in a netlist, at most 64 characters, longer ones are refused |
| `T` `F` `Del` | turn, flip or erase the selected part; drag it to move it |
| `G` | make the point under the pointer the reference; without a mark it is the second node of the first source |
| `Ctrl+Z` `Ctrl+Y` | undo and redo, up to 200 changes |
| `Ctrl+O` `Ctrl+S` `Ctrl+Shift+S` | open, save, save as; a file can also be dropped on the window |
| `Home` `+` `-`, wheel, right button | show everything, zoom, move the view |

Points with the same name are one node, even without a wire between them. Files are netlists with `.place` lines. If the
positions are missing or do not fit, the parts are arranged automatically, which is readable but not pretty. Title, models,
options, analyses and `.print` of a file are kept when it is saved; comments and `.param` are not, the numbers take their
place. The editor has no symbols for E, G, F and H and does not open files with them, nor files with more than 2000 parts.

Without a display the editor ends with a message and exit code 1. `nodewise-editor --screenshot picture.bmp FILE` draws one
picture and needs none.

## How it works

- **Equations.** Modified nodal analysis: one unknown for every node, and one for every current that cannot be written as
  a function of voltages. They are solved with sparse LU decomposition in arithmetic with about 32 digits. That is why a
  resistor of 1 micro-ohm next to one of 1 tera-ohm costs no accuracy, and why a determinant of 0 is recognized instead of
  giving huge numbers. A voltage or current that cannot be told from the rounding errors is shown as 0; small ones next to
  large ones are kept.
- **Checks before the calculation.** Nodes without a connection to node 0, nodes that only get current pushed into them,
  and loops in which nothing determines the current are found from the structure alone.
- **Diodes.** Newton iteration with limited steps. If it does not settle, the conductance in parallel to the diodes is
  lowered in steps, and after that the sources are turned up in steps.
- **Transient analysis.** Trapezoidal rule, or backward Euler as an option and right after every corner of a waveform.
  The step follows the estimated error and always ends at corners. Output rows between two steps are interpolated; in a
  circuit with diodes they are solved, because voltages can change abruptly there.

## Limits of the model

- Every part of a circuit needs a connection to node 0. Two separate circuits in one file work if each of them contains it;
  in a drawing, which has one reference, a wire between the two does it and carries no current.
- Ideal wires side by side or in a ring are refused, because nothing determines how the current divides between them. Leave
  one out, or give it a small resistance.
- There are no transistors, no transformers or coupled inductors, no temperature dependence apart from the thermal voltage
  of the diodes, and no noise or distortion analysis.
- The capacitance of a diode is constant. The saturation current does not change with the temperature.
- Files for SPICE programs work only as far as they use what is described above. In particular the first line is not a
  title.
- The transient analysis gives up with the time it has reached when it would need steps shorter than 1e-12 of the stop
  time. Before that it crosses such places with up to 1000 steps of the shortest length without controlling their error, so
  events that are faster than this are not resolved.
- Circuits with diodes and sources with gain can have several solutions. One of them is found, or none.

## Tests

`ctest` runs the library tests, the tests of the editor without a window, the tests of both programs, and a build of a
separate project that uses the installed library. Among other things they compare 20000 random networks with a second solver
that calculates in exact fractions, check the balance of currents and powers, superposition and reciprocity, the order of the
integration methods, agreement of transient and AC analysis, and thousands of damaged netlists.

## Speed

`nodewise-bench` measures. This is one thread on a shared virtual machine (Intel Xeon, 2.1 GHz, GCC 13.3, Release) on
which other programs were running, so single figures vary by a factor of about two:

```text
nodewise 1.0.0, fastest of 3 runs, one thread

                                                 nodes   parts          time
operating point, ladder                           4992    9981       10.5 ms
operating point, grid 70 x 70                     4900    9661      126.1 ms
operating point, random connections               1000    3001      319.2 ms
operating point, everything connected              200   19901       70.1 ms
transient, RC line, 1000 rows                      302     601       79.8 ms
transient, 50 rectifiers, 5 periods, 1000 rows      52     151       72.4 ms
```

The time depends on how much is connected with how much. A chain or a grid of thousands of nodes takes a fraction of a
second. 10000 resistors between 5001 nodes chosen at random, which have no such structure (and need `--max-nodes 5001`),
took 7 to 8 seconds of processor time, and with ten times as many resistors it was not finished after 100 seconds.
