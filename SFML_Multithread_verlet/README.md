# Falling discs

Thousands of equal discs fall into a closed box, collide and pile up. The motion is computed with Verlet integration,
several threads share the work, and the result is the same down to the last bit for any number of threads.

There are four parts:

- `verlet`, a C++17 library that needs only the standard library. It has no window and prints nothing.
- `verlet-run`, a command line program that computes a scene and reports or saves the result.
- `verlet-bench`, which measures the speed for several numbers of discs and threads.
- `verlet-view`, an optional window that shows a scene live.

## Build

On Ubuntu 24.04:

```
sudo apt install g++ cmake libgtest-dev libsfml-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`libsfml-dev` is only needed for `verlet-view`; without SFML 2.6 CMake says that the viewer is skipped. SFML 3 has a
different interface and is not supported. Without `libgtest-dev` GoogleTest 1.14.0 is downloaded. With `xvfb` installed,
the tests also run the viewer.

| Option | Default | Meaning |
|---|---|---|
| `VERLET_BUILD_VIEWER` | `ON` | build `verlet-view` if SFML is there |
| `VERLET_FETCH_SFML` | `OFF` | download SFML 2.6.2 if it is not installed, without its audio and network parts |
| `VERLET_SANITIZE` | empty | for example `address,undefined` or `thread` |
| `BUILD_TESTING` | `ON` | build the tests |
| `BUILD_SHARED_LIBS` | `OFF` | build the library as a shared one |

`cmake --install build --prefix DIR` installs the programs and the library. A CMake project then finds it with
`find_package(verlet)` and links `verlet::verlet`:

```cpp
#include <iostream>
#include <verlet/world.hpp>

int main() {
    verlet::TaskPool pool(2);  // threads
    verlet::Settings settings;
    settings.width = 20;
    settings.height = 10;
    verlet::World world(settings, pool);
    world.add({5, 5}, {3, 0});  // position, velocity
    world.add({12, 5});
    for (int frame = 0; frame < 60; ++frame) world.advance_frame();
    for (verlet::World::Id id = 0; id < world.size(); ++id) {
        const verlet::Vec2 place = world.position(id);
        std::cout << "disc " << id << " at " << place.x << ", " << place.y << '\n';
    }
}
```

This prints

```
disc 0 at 8, 9.5
disc 1 at 12, 9.5
```

## Command line

Without options, `verlet-run` computes ten seconds of the scene `jet`:

```
$ verlet-run
scene            jet, seed 1, box 120 x 80, disc radius 0.5
discs            4000 of 4000, 32.7 % of the box
simulated time   10.000 s in 4800 steps
threads          4
kinetic energy   361722.446
potential energy 1026997.750
overlap          largest 0.01778, average 0.00073 diameters in 2354 pairs
largest speed    34.332
checksum         2148c9c41966e69d
```

| Scene | |
|---|---|
| `jet` | discs shoot in from the right wall, just below the ceiling, until their number is reached |
| `block` | a dense block hangs in the box, falls and collapses |
| `rain` | discs drop from random places below the ceiling until their number is reached |
| `gas` | no gravity: discs all over the box fly in random directions |

| Option | Meaning |
|---|---|
| `--scene NAME` | one of the scenes above |
| `--discs N` | number of discs, default 4000, at most 5000000 |
| `--size WxH` | size of the box, default 120x80; any size from one disc up to 1e9 |
| `--radius R` | radius of the discs, default 0.5 |
| `--gravity X,Y` | acceleration, default 0,10, for `gas` 0,0. **y points down**, on the screen and in all files |
| `--drag D` | air drag: the speed falls by the factor e^-D per second. Default 0, no drag at all |
| `--restitution E` | part of the speed that comes back from a hit: 0 (default) means no bounce, 1 means that nothing is lost. Hits slower than 8 steps of free fall never bounce |
| `--steps N` | steps per frame of 1/60 s, default 8. Small or very fast discs need more, see the limits below |
| `--iterations N` | contact iterations per step, default 3. Up to 16 follow while discs are still too close |
| `--seed N` | start of the random numbers, default 1 |
| `--threads N\|auto` | 1 to 256, default one per processor. Never changes the result |
| `--seconds S` | simulated time, default 10, rounded to whole frames |
| `--state FILE\|-` | write the last position and velocity of every disc |
| `--stats FILE\|-` | write one line of figures per frame |
| `--checksum` | print nothing but the checksum |
| `--quiet` | no report |

With `-` the CSV goes to standard output and the report to standard error. Exit status: 0 success, 1 the run failed (a
file could not be written; what was written until then stays), 2 wrong usage. A scene is refused if the discs would
cover more than 85 % of the box.

```
$ verlet-run --scene block --discs 3 --seconds 1 --state - --quiet
id,x,y,vx,vy
0,36.64082807875862,29.200000000000017,0,9.999999999999977
1,37.69978908786314,29.200000000000017,0,9.999999999999977
2,38.76105013767934,29.200000000000017,0,9.999999999999977
```

The numbers are written so that reading them gives the same bits again. `--stats` has these columns:

```
$ verlet-run --scene block --discs 300 --seconds 0.05 --stats - --quiet
t,discs,kinetic,potential,max_overlap,mean_overlap,max_speed,contacts
0.016666666666666666,300,4.166666666666659,162213.06030374006,0,0,0.16666666666666663,0
0.03333333333333333,300,16.666666666666636,162200.56030374,0,0,0.33333333333333337,0
0.05,300,37.50000000000001,162179.72697040654,0,0,0.5000000000000003,0
```

Energies are for discs of mass 1; the potential energy is 0 where gravity cannot pull a disc any further. Overlaps are
given in diameters: 0 is a mere touch, 1 means the same place. `contacts` counts the pairs that overlap.

The checksum is 64-bit FNV-1a over 40 bytes per disc in the order of creation: its number as a 64-bit integer and then
x, y, vx, vy as IEEE 754 doubles, all little-endian. It can be computed from the file of `--state`.

## Viewer

`verlet-view` takes the same options for the scene. This is `verlet-view --discs 3000 --frames 500 --screenshot jet.png`:

![Thousands of coloured discs swash through a box and pile up at its walls](doc/jet.png)

| Input | |
|---|---|
| `Space` | stop or continue adding discs |
| `P` | pause and go on |
| `N` | one frame while paused |
| `R` | start the scene again |
| `+` / `-` | simulated time faster / slower, up to 8x |
| `S` | limit of 60 pictures per second on / off. The simulation keeps its speed |
| `C` | colour by order of creation or by speed |
| left mouse button, drag | move the view |
| mouse wheel | zoom by 1.2 per notch, at the pointer |
| `F` | show the whole box |
| `H` | show or hide the help |
| `Esc` | quit |

The title of the window shows the number of discs, the simulated time and the milliseconds for physics and drawing.
Simulated time follows the clock. If the machine is too slow for that, the simulation falls behind, and the title says
how much. It also says when discs are so fast that they can fly through each other.

`verlet-view` prints the report of `verlet-run` when it ends. `--frames N` shows exactly N frames and then ends by
itself, with the checksum that `verlet-run` has after the same time; `--screenshot FILE` saves the last of them as
`.png`, `.bmp`, `.tga` or `.jpg`. Without a display `verlet-view` ends with a message and status 1.

## How it works

**Integration.** Position Verlet (Störmer 1907, Verlet 1967) in its velocity form: half a step of gravity, a step of
motion, half a step of gravity. For constant gravity it is exact, whatever the step. Drag uses the exact solution of
dv/dt = g - D v over each half step, so its strength does not depend on the number of steps. Everything is computed in
double precision.

**Contacts.** Each contact is a condition on positions (Jakobsen 2001; Müller et al. 2007): two discs that are too close
are moved apart by the same amount, which keeps the total momentum. The contacts are solved one after the other
(Gauss-Seidel), at least 3 times per step and up to 16 times while a contact is off by more than 2 % of a diameter. The
new velocity follows from the distance really moved.

- Approach during a step is undone completely. An overlap from before the step shrinks at 20 units per second at most, so
  discs that start in one heap push each other apart calmly instead of exploding.
- Two discs in exactly the same place part in a direction derived from their numbers.
- With restitution, two discs that fly into each other bounce like two balls that are alone in the world. A disc that
  hits several others in one step bounces off one after the other, always in the same order. No such hit adds energy,
  and with restitution 1 none takes any away.
- Two kinds of hits never bounce, whatever the restitution: those slower than 8 steps of free fall (0.17 units per
  second with the default settings), or discs at rest would tremble; and those of discs that already overlap by more
  than 2 %, or a box with too many discs would boil.

**Search.** The discs are sorted into the cells of a grid by counting sort. A cell holds any number of discs, and memory
grows with discs plus cells. In a large, nearly empty box the cells grow, so that there are never more than four per disc
plus 1024. The discs themselves are stored in the order of the cells, which keeps neighbours close in memory.

**Threads.** The cells form strips. Strip n handles the contacts inside itself and with strip n + 1. Strips with even
numbers have no disc in common, so they run side by side; after them come all with odd numbers. Work is cut into pieces of
fixed size, never by the number of threads. Threads without work sleep. An exception in a task reaches the caller, and
the pool stays usable.

References: L. Verlet, *Computer "Experiments" on Classical Fluids*, Physical Review 159 (1967) 98; E. Hairer, C. Lubich,
G. Wanner, *Geometric Numerical Integration Illustrated by the Störmer-Verlet Method* (2003); T. Jakobsen, *Advanced
Character Physics* (2001); M. Müller et al., *Position Based Dynamics* (2007).

## The same bits

The same options give the same checksum for any number of threads and in every run. The tests require it for 1, 2, 3, 4, 7
and 16 threads in boxes of 100 x 100, 30 x 60, 7.5 x 200 and 200 x 7.5 while discs are being added.

```
$ for n in 1 2 3 16; do verlet-run --discs 1500 --seconds 3 --threads $n --checksum; done
238e17a64eb5f6ef
238e17a64eb5f6ef
238e17a64eb5f6ef
238e17a64eb5f6ef
```

The library uses only operations that IEEE 754 defines exactly (+, -, x, /, square root), and the build forbids the
compiler to join a multiplication and an addition into one operation. On the machine named below, all four scenes gave the
same checksums with GCC 13.3 and Clang 18.1, each without optimisation, with `-O3`, and with `-O3 -march=native`.

There the guarantee ends. Options such as `-ffast-math` break it. Other processor families should give the same bits, but
only x86-64 was tested. Another version of this program may compute other values.

## Accuracy

Measured with this program. The tests require the limits in the last column.

| Case | Result | Limit |
|---|---|---|
| free fall over 160 units in 4 s with 1, 8 and 32 steps per frame | off by less than 1e-10 units | 0.1 % |
| the same with drag 0.5, against the exact solution | off by 2.2e-6, 3.4e-8 and 2.2e-9 of the way | 1 % |
| 12 discs heaped into 0.6 x 0.6, no gravity, 10 starts | no overlap after 5 s, largest speed 20.7 | overlap 0.01, speed 25 |
| 100 discs heaped into 0.6 x 0.6, the same | no overlap after 5 s, largest speed 22.4 | overlap 0.01, speed 25 |
| pile of 3000 discs in 100 x 100, 12 s after the last one | overlap at most 0.0023, on average 0.0002, RMS speed 0.04 | 0.05, 0.01, 1 |
| pile of 12,000 discs in 60 x 300, 10 s after the start | overlap at most 0.020, on average 0.0006; 0.033 at the worst moment | 0.05, 0.01 |
| energy of a falling block, highest rise above an earlier value, 40 runs with restitution 0, 0.3, 0.8 and 1 | at most 0.023 % of the start value | 0.5 % |
| energy of the `gas` with 2000 discs and restitution 1, after 60 s | equal to the start value to 14 digits | 9 digits |

Without restitution, 2.9 % of the energy of this gas are left after 5 s.

## Speed

`verlet-bench` lets a block of discs collapse in a box twice its area and measures the time per step, after two seconds of
simulated time that are not counted. It ends with status 1 if two rows with the same number of discs have different
checksums. `--discs`, `--threads`, `--seconds`, `--warm-up` and `--csv` change what is measured and written.

```
$ verlet-bench --seconds 2
processors: 4
    discs  threads   steps  median ms    lowest   highest  million/s*  speed-up  checksum
     2000        1     960      0.313     0.253     0.738         6.38      1.00  fdee1575cfccef72
     2000        2     960      0.207     0.187     0.539         9.67      1.52  fdee1575cfccef72
     2000        4     960      0.196     0.182     0.446        10.22      1.60  fdee1575cfccef72
    10000        1     960      1.962     1.167    11.717         5.10      1.00  bd23ce7e6535f79e
    10000        2     960      2.314     1.081     8.289         4.32      0.85  bd23ce7e6535f79e
    10000        4     960      1.961     1.003     7.398         5.10      1.00  bd23ce7e6535f79e
    40000        1     960     17.942     5.657    62.979         2.23      1.00  cd7bde206c38b04a
    40000        2     960     16.206     4.869    43.439         2.47      1.11  cd7bde206c38b04a
    40000        4     960     29.588     7.223    85.116         1.35      0.61  cd7bde206c38b04a
* discs moved by one step per second, in millions
```

This was a virtual machine with 4 processors (Intel Xeon, 2.1 GHz), GCC 13.3, build type `Release`. **Other programs kept
it busy**: the load average was 5.9 at the start and 8.5 at the end. The threads often had to wait for a processor, so the
medians are far above the lowest times, and the speed-up says next to nothing about a free machine. The column `lowest`
comes closest to one.

## Tests

If the viewer is built, `ctest` runs 114 tests and a long one, a pile of 12,000 discs, which `ctest -LE slow` leaves out.
The 114 tests need about 24 seconds of processor time.

They compare free fall and drag with the exact solutions, the contact search with a comparison of all pairs in 200 random
layouts, and the checksum with a second implementation. They check momentum, energy and speed limits, piles, heaps of
discs in one place and boxes with more discs than they can hold, the same bits for any number of threads, the thread
pool, and the finished programs with right and wrong usage. If a virtual display is available, the viewer has to show the
same bits as `verlet-run`.

The tests can fail: with at most four discs per cell, the comparison with all pairs reports missing contacts, and with
an order of the discs that depends on the threads, the comparison of the checksums fails.

## Limits

- All discs have the same size and mass. They do not rotate, and there is no friction between them or at the walls. A
  column of discs that stand exactly on top of each other along a wall therefore stays up, because nothing pushes it
  aside.
- Contacts behave like soft clay by default: nearly all speed towards each other is lost in a hit. `--restitution`
  changes that.
- Contacts are solved approximately. Discs under a heavy load stay slightly compressed.
- Contacts are looked for once per step. Two discs that approach each other by more than a diameter per step can fly
  through each other. With discs of the default size this takes 480 units per second, with a radius of 0.05 only 48. The
  programs warn when a disc has gone more than half a diameter in one step, and suggest a value for `--steps`; the
  library has `World::longest_move()`.
