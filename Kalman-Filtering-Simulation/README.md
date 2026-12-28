# Kalman filter simulation

A car-like vehicle drives over a flat plane. A GPS receiver, a gyroscope and a scanner for fixed beacons observe it,
each with its own noise and its own faults. A Kalman filter turns these measurements into an estimate of position,
heading and speed, and says how sure it is. The simulation knows the truth, so it can show how good the estimate is
and whether the filter judges its own errors correctly.

There are three parts:

- `kfs`, a C++17 library with the vehicle, the sensors and three filters (linear, extended, unscented). It has no
  window, prints nothing and needs only Eigen.
- `kfsim`, a command line program that runs scenarios, compares filters and writes CSV.
- `kfview`, an optional window that shows a run while it happens.

## Build

On Ubuntu 24.04:

```
sudo apt install g++ cmake libeigen3-dev libgtest-dev libsdl2-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`libsdl2-dev` is only needed for `kfview`; without it CMake says that the viewer is skipped. Without `libgtest-dev`
GoogleTest 1.14.0 is downloaded. Options: `-DKFS_BUILD_VIEWER=OFF`, `-DBUILD_TESTING=OFF`,
`-DKFS_SANITIZE=address,undefined`.

`cmake --install build --prefix DIR` installs the programs and the library. A CMake project then finds it with
`find_package(kfs)` and links `kfs::kfs`:

```cpp
#include <iostream>
#include <kfs/simulation.hpp>

int main() {
    const kfs::Scenario scenario = kfs::parse_scenario(kfs::builtin_scenarios()[2].text, "turns");
    kfs::RunOptions options;
    options.filter = kfs::FilterKind::unscented;
    kfs::Simulation simulation(scenario, options);
    while (!simulation.finished()) simulation.step();
    std::cout << "position RMSE " << simulation.statistics().position_rmse().value() << " m\n";
}
```

This prints `position RMSE 2.84439 m`. The filters can also be used alone, with measurements from anywhere: see
`kfs/filter.hpp`.

## Command line

The examples assume that the programs are installed. Without an installation write `build/kfsim` and `build/kfview`.
Without options, `run` takes the scenario `turns` and the extended filter:

```
$ kfsim run
scenario      sharp turns at constant speed
filter        ekf, seed 1
run           1500 steps of 0.1 s
estimate      first after 3 s, 0 restarts
position      RMSE 2.85 m (x 1.88, y 2.14), largest error 9.75 m
heading       RMSE 6.34 deg
speed         RMSE 0.74 m/s
gyro offset   error at the end -0.007 deg/s
NEES          whole state 3.42 (expected 5), position 1.93 (expected 2)

sensor        taken     used rejected    other   faulty believed   NIS (expected)
gyro           1500     1500        0        0        0        0                -
gps             151      147        0        4        0        0         2.06 (2)
```

RMSE is the root mean square error over all steps that have an estimate. NEES is the squared error measured in units
of the claimed uncertainty. On average it equals the number of estimated quantities if the claims are right; "Accuracy"
explains why it is lower here. NIS is the same for the difference between a measurement and its prediction. "Believed"
counts the faulty measurements that the filter has used.

All filters side by side, averaged over 20 seeds, errors counted from 30 s on:

```
$ kfsim compare --scenario turns --runs 20 --from 30
kfsim: warning: the linear filter uses GPS only and ignores the gyro
scenario  sharp turns at constant speed
seeds     1 and the following, 20 in all

            position error, m   heading     speed   gyro offset      NEES        GPS fixes    wrong
filter      RMSE    largest      deg         m/s   at end, deg/s  (expected)  used refused   beacons
lkf         4.37      25.18    28.63        0.96               -    4.09 (4)  2979       1         -
ekf         2.72      10.60     1.99        0.79           0.012    3.18 (5)  2923       4         -
ukf         2.72      10.59     1.96        0.79           0.012    3.14 (5)  2923       4         -
```

Is a filter consistent? At any moment the NEES averaged over many runs should lie inside the 95 % band of the chi-square
distribution:

```
$ kfsim check --scenario hard --from 30
scenario  long course with every difficulty
filter    ekf
seeds     1 and the following, 50 in all; 3901 of 4200 steps have an estimate in all runs

                         average  expected      95 % band  steps inside
NEES, whole state           3.27         5     4.16 to 5.91        6.5 %
NEES, position              1.87         2     1.48 to 2.59       85.2 %
NIS, GPS                    1.98         2
NIS, beacons                1.97         2

Below the expected value: the filter is more careful than necessary. Above: too sure of itself.
```

`kfsim list` names the built-in scenarios and `kfsim show NAME` prints one as a file, a good start for an own scenario.

```
$ kfsim list
straight              straight line from the origin
far-start             straight line far from the origin
turns                 sharp turns at constant speed
stop-and-go           sharp turns with changing speed
straight-beacons      straight line from the origin, with beacons
far-start-beacons     straight line far from the origin, with beacons
turns-beacons         sharp turns at constant speed, with beacons
stop-and-go-beacons   sharp turns with changing speed, with beacons
hard                  long course with every difficulty
hard-anonymous        the long course with unidentified beacons
```

| Option | Meaning |
|---|---|
| `--scenario NAME\|FILE\|-` | built-in scenario, file, or standard input |
| `--filter lkf\|ekf\|ukf` | linear, extended (default), unscented |
| `--seed N` | 0 to 18446744073709551615, default 1; the same seed always gives the same bytes |
| `--duration S` | simulated seconds in place of those of the scenario |
| `--no-gate` | believe every measurement, to see the damage that faulty ones do |
| `--from S` | count errors from this time on |
| `--runs N` | `compare` and `check`: number of seeds |
| `--csv FILE\|-` | `run`: truth, estimate, claimed standard deviations and NEES for every step |
| `--measurements FILE\|-` | `run`: every measurement and what the filter did with it |
| `--quiet` | `run`: no report |

With `-` for CSV on standard output, the report goes to standard error. An output file is overwritten without a
question, except the scenario file of the same run. Exit status: 0 success, 1 the run failed (a file
could not be written, the filter broke down), 2 wrong usage or bad scenario. If a covariance matrix ever stops being
positive definite, the run ends with an error and does not go on with wrong numbers.

The columns of `--csv` are

```
t,true_x,true_y,true_heading_deg,true_speed,true_gyro_offset_deg_s,est_x,est_y,est_heading_deg,est_speed,
est_gyro_offset_deg_s,sd_x,sd_y,sd_heading_deg,sd_speed,sd_gyro_offset_deg_s,nees
```

Fields without a value stay empty: before the filter has found its start, the heading of the linear filter near
standstill, the gyro offset without a gyro. `--measurements` has the columns

```
t,sensor,value_1,value_2,true_beacon,assigned_beacon,nis,verdict,accepted,faulty
```

with turn rate in degrees per second (`gyro`), x and y (`gps`) or range and bearing in degrees (`beacon`) as values, and
one of the verdicts `used`, `starting` (kept for finding the start), `rejected` (too unlikely), `unassigned` (no beacon
fits, or more than one), `unknown` (beacon number not on the map), `too_close`, `ignored` (this filter does not use the
sensor) and `invalid`.

## Viewer

![The viewer: the vehicle on its way with GPS fixes, beacons and the estimate](doc/viewer.png)

`kfview` takes the same `--scenario`, `--filter`, `--seed`, `--duration` and `--no-gate`. The map follows the vehicle.
White is the truth, blue the estimate with an ellipse that contains the true position with 95 % probability. Refused
fixes and beacon echoes that the filter could not use have their own marks. In a small window only the texts that fit
are shown.

| Key | |
|---|---|
| `1` ... `9`, `0` | built-in scenario 1 ... 10 |
| `R` | start again |
| `Space` | pause and go on |
| `N` | one step while paused |
| `]` / `[` | faster / slower, 1x (real time) to 50x |
| `+` / `-`, mouse wheel | zoom |
| `F` | next filter |
| `H` | show or hide the help |
| `Esc` | quit |

Digits, brackets, `+` and `-` count as they are typed, whatever the keyboard needs for them, such as `AltGr` or shift.

`--frames N` shows N pictures with one simulation step each and stops; `--screenshot FILE` then saves the last one as
BMP. At the end `kfview` prints the report of `kfsim run`. It also works with `SDL_VIDEODRIVER=dummy`; without any
display it ends with a message and status 1.

## Scenario files

```
[scenario]
name = figure eight
duration_s = 90
step_s = 0.05

[vehicle]
start = 10 -5 90 0          # x, y, heading in degrees, speed

[gps]
rate_hz = 2
noise_m = 2.5
fault_probability = 0.03
fault_kind = jump
fault_size_m = 80
outage = 40 60 25           # circle: x, y, radius. May be repeated

[gyro]
rate_hz = 20
noise_deg_s = 0.05
offset_deg_s = 1.5

[beacons]
rate_hz = 5
range_m = 2 80              # smallest, largest
range_noise_m = 0.5
bearing_noise_deg = 1
identity = no
random = 60 150             # number, half width of the square in which they lie
at = 12 40                  # one beacon at a fixed place. May be repeated

[course]
goto 10 60 6
turn 180 4
goto -40 20 -2
stop 5
```

`#` starts a comment. A sensor whose section is missing is switched off. Keys may appear once unless the table says
otherwise. Mistakes are reported with file, line and reason:

```
$ kfsim run --scenario bad.txt
kfsim: bad.txt:3: noise must be from 0 to 1e+06, not '-2'
```

| Section | Key | Default | Meaning |
|---|---|---|---|
| `[scenario]` | `name` | unnamed | |
| | `duration_s`, `step_s` | 60, 0.1 | the number of steps is computed once from both |
| `[vehicle]` | `start` | 0 0 0 0 | x, y, heading in degrees, speed |
| | `wheelbase_m` | 2.7 | |
| | `max_speed`, `max_accel` | 15, 2.5 | m/s and m/s^2 |
| | `max_steer_deg`, `steer_rate_deg_s` | 35, 60 | steering angle and how fast it changes |
| `[gps]` | `rate_hz`, `noise_m` | 1, 3 | noise is always one standard deviation, here for each axis |
| | `fault_probability` | 0 | |
| | `fault_kind` | jump | `jump` in a random direction, `origin`: reports (0, 0), `stuck`: repeats the last fix |
| | `fault_size_m` | 100 | length of a jump |
| | `outage` | none | circle x, y, radius; may be repeated |
| | `outage_kind` | silent | `silent`: no fix inside, `faulty`: only faulty ones |
| `[gyro]` | `rate_hz`, `noise_deg_s` | 10, 0.05 | |
| | `offset_deg_s` | 0 | constant error |
| | `offset_walk_deg_s` | 0 | standard deviation of its change after one second |
| `[beacons]` | `rate_hz` | 5 | scans per second |
| | `range_m` | 1 80 | smallest and largest distance |
| | `range_noise_m`, `bearing_noise_deg` | 1, 1 | |
| | `field_of_view_deg` | 360 | centred on the heading |
| | `miss_probability` | 0 | for each beacon in each scan |
| | `false_detections` | 0 | average number per scan |
| | `identity` | yes | does the scanner tell which beacon it sees? |
| | `random` | none | number, half width of the square, optionally x and y of its centre |
| | `at` | none | one beacon at x, y; may be repeated |
| `[filter]` | `gate_probability` | 0.999 | share of good measurements that pass the test |
| | `speed_noise` | 1 | process noise of the speed after one second, in m/s |
| | `turn_noise_deg` | 0.2 | process noise of the heading after one second, with a gyro |
| | `free_turn_noise_deg` | 25 | the same without a gyro |
| | `velocity_noise`, `steady_velocity_noise` | 2, 0.2 | linear filter, in turns and on straight stretches |
| | `offset_sd_deg_s` | 5 | what is known about the gyro offset at the start |
| | `gps_noise_m`, `gyro_noise_deg_s`, `range_noise_m`, `bearing_noise_deg` | the true ones | assumed sensor noise, for a deliberate mismatch |
| | `travel` | forward | direction of travel assumed when GPS alone decides: `forward` or `backward` |
| | `start_sd` | none | position, heading in degrees, speed: a known start with these standard deviations |
| | `start_pose` | true start with random errors | x, y, heading, speed; needs `start_sd` |

The orders in `[course]` are followed one after the other. A negative speed means reverse.

| Order | Meaning |
|---|---|
| `goto X Y SPEED` | drive to a point; it counts as reached within 1.5 m |
| `turn HEADING SPEED` | turn until the vehicle points there, within 0.5 degrees |
| `hold SECONDS SPEED` | go straight on |
| `stop SECONDS` | brake and stand still that long |

If the vehicle has turned by 450 degrees in one direction since an order began, it circles around a point that it cannot
reach. It then goes on with the next order, and a warning names the line. After the last order it brakes to standstill.

Limits: 1 MiB per file, 10,000 beacons, 10,000 orders, 1,000 outages, 10 million steps, 1,000 Hz, 1 million
measurements in one step, and 1,000,000 for any coordinate, distance, speed or time. Values that must not be 0 have to
be at least 0.000001.

## How it works

**Vehicle.** The kinematic bicycle model: turn rate = speed * tan(steering angle) / wheelbase. For constant steering the
path is computed as an exact arc, so circles close however long the step is.

**Random numbers.** SplitMix64 and the polar method, both written out in the project, so the numbers do not depend on
the standard library. Every source of chance has its own sequence: switching one sensor off does not change the
others.

**Filters.** All of them predict over the time that has really passed, for every measurement and every step. Process
noise is a density per second, so the tuning does not depend on step or sensor rates. Updates use a Cholesky solver
and the Joseph form.

| | State | Uses |
|---|---|---|
| `lkf` | x, y and the velocity along both | GPS |
| `ekf` | x, y, heading, speed, gyro offset | GPS, gyro, beacons |
| `ukf` | the same | the same |

- The linear filter runs a steady and an agile version side by side and weighs them by how well they predict the fixes
  (interacting multiple models). One noise level cannot serve both a straight road and a sharp corner.
- The extended filter linearises with derivatives, the unscented one with sigma points (alpha = 1, beta = 2, kappa =
  0, so no weight is negative). The unscented update is written as statistical linearisation, which allows the Joseph
  form. While the heading is uncertain by more than 0.8 rad (46 degrees), the unscented filter uses the derivatives,
  too: sigma points would then reach around the circle and make the filter far too sure of its position.
- All differences of angles are wrapped. Directions are averaged as unit vectors.
- Without a gyro both assume straight travel and much more process noise for the heading.

**Start.** No filter trusts a single fix. The linear one waits for two that agree within noise and possible travel. The
others lay the path that the gyro has measured through at least three such fixes, as soon as the vehicle has moved far
enough to show its direction. The longer they have been waiting, the clearer the movement has to be, because the noise
of a standing vehicle looks like travel now and then: in 1000 s of standing, 1 of 200 runs started too early. With
beacons in view they search for the only pose from which the map looks like the scan, which takes one scan if the
beacons are identified and two fixes more if not. Until then there is no estimate.

**Faulty measurements.** Each one is tested against a chi-square limit (13.82 for two components). A filter that is
wrong and sure of itself would refuse all good fixes for ever. After 5 refused fixes in a row that agree with each
other it therefore starts anew, unless the beacons still confirm the estimate; 15 scans in a row whose echoes fit
nowhere have the same effect. If the position is so doubtful that no beacon can be used, a scan that shows the place by
itself replaces the estimate.

**Beacons without identity.** Each echo is compared with every beacon in reach by its likelihood. The best one is
taken if it passes the test and is clearly better than the second. No beacon is used twice in a scan, and what remains
unclear is counted but not used. A beacon closer than 1 m, or than three standard deviations of the position, is
skipped, because its direction means nothing.

References: Bar-Shalom, Li, Kirubarajan, *Estimation with Applications to Tracking and Navigation*; Simon, *Optimal
State Estimation*; Thrun, Burgard, Fox, *Probabilistic Robotics*; Julier, Uhlmann, *Unscented Filtering and Nonlinear
Estimation* (2004); Wan, van der Merwe, *The Unscented Kalman Filter for Nonlinear Estimation* (2000); Blom,
Bar-Shalom, *The Interacting Multiple Model Algorithm* (1988).

## Accuracy

Measured with `kfsim compare --runs 20 --from 30`: RMSE of the position in two dimensions, its largest error in all
runs, RMSE of heading and speed, and average NEES. GPS has 3 m of noise per axis and one fix per second. The unscented
filter differs from the extended one by at most 0.05 degrees and 0.03 m in these scenarios.

| Scenario | Filter | Position, m | Largest, m | Heading, deg | Speed, m/s | NEES |
|---|---|---|---|---|---|---|
| `straight` | lkf | 2.79 | 10.34 | 4.72 | 0.47 | 1.85 (4) |
| `straight` | ekf | 2.65 | 10.64 | 1.10 | 0.77 | 2.48 (5) |
| `far-start` | lkf | 2.79 | 10.34 | 2.94 | 0.50 | 1.85 (4) |
| `far-start` | ekf | 2.73 | 8.67 | 0.74 | 0.80 | 2.53 (5) |
| `turns` | lkf | 4.37 | 25.18 | 28.63 | 0.96 | 4.09 (4) |
| `turns` | ekf | 2.72 | 10.60 | 1.99 | 0.79 | 3.18 (5) |
| `stop-and-go` | lkf | 4.11 | 13.61 | 25.79 | 1.88 | 4.01 (4) |
| `stop-and-go` | ekf | 3.34 | 16.77 | 2.18 | 1.91 | 5.86 (5) |
| `straight-beacons` | ekf | 0.34 | 2.25 | 0.16 | 0.40 | 2.54 (5) |
| `far-start-beacons` | ekf | 0.39 | 2.46 | 0.16 | 0.41 | 2.37 (5) |
| `turns-beacons` | ekf | 0.28 | 1.44 | 0.14 | 0.38 | 2.52 (5) |
| `stop-and-go-beacons` | ekf | 0.31 | 1.70 | 0.14 | 0.64 | 2.99 (5) |
| `hard` | lkf | 45.23 | 253.26 | 71.17 | 3.17 | 3.73 (4) |
| `hard` | ekf | 0.17 | 0.87 | 0.11 | 0.40 | 3.21 (5) |
| `hard-anonymous` | ekf | 0.17 | 0.86 | 0.11 | 0.41 | 3.21 (5) |

- The speed of the vehicle changes with up to 2.5 m/s^2, which GPS alone shows only after some seconds. This is why
  `stop-and-go` has the largest errors of the scenarios without beacons.
- Where the vehicle drives steadily, NEES lies below the expected value. This is a deliberate reserve: `speed_noise` and
  `turn_noise_deg` are chosen for braking and turning, which do not happen there, so the filter claims less than it
  knows. The example below shows it. The tests require 5 within three standard errors without the reserve, also with
  another step and another rate of the gyro, and an average within 15 % of the expected value if the truth is drawn from
  exactly the model that the filters assume.
- The linear filter judges fixes by its agile version. On straight stretches its NIS for GPS is therefore low, too: 1.37
  in `straight`, where 2 is expected.
- `hard` has 5 % faulty fixes, two regions without GPS, a gyro offset of -2.5 degrees per second that wanders, missed
  and false beacon echoes, reversing and stops. Without identified beacons (`hard-anonymous`), 0.011 % of the used
  echoes were taken for the wrong beacon.
- The linear filter is no match for `hard`: it gets lost in the regions without GPS.

A steady drive without the reserve, as `steady.txt`:

```
[scenario]
duration_s = 120
[vehicle]
start = 0 0 35 6
[gps]
[gyro]
[beacons]
random = 100 400
[filter]
speed_noise = 0.00001
turn_noise_deg = 0.00001
offset_sd_deg_s = 0.01
start_sd = 3 5 1
[course]
hold 120 6
```

`kfsim check --scenario steady.txt --runs 200` reports a NEES of 4.84 (5 expected). Without the lines `speed_noise` and
`turn_noise_deg`, that is with the usual reserve, it is 2.26.

## Tests

The 241 tests took 22 seconds one after the other, and 19 seconds with `ctest -j2`, on a busy machine with 4
processors. They compare the random numbers and all three filters with an independent implementation in Python
(`tests/reference/reference_values.py`), the Jacobian matrices with numerical differentiation and the unscented with
the linear update on linear problems. They check the consistency of all filters over 50 runs, the accuracy in the
built-in scenarios, recovery after the vehicle was moved by 200 m, faulty and missing sensors, long gaps without
measurements, every error message of the scenario reader, random garbage, and the finished programs including exit
status and CSV.

## Limits

- The world is flat, and the vehicle does not slip.
- The beacon map has to be known. The program does not build maps.
- The linear filter takes the direction of travel for the heading. Below 0.5 m/s it reports none, and in reverse it is
  180 degrees off.
- With GPS and gyro alone, "forward" and "backward with the opposite heading" look the same for ever. The filter assumes
  that the vehicle goes forward when it finds its start; `travel = backward` changes that. For the same reason a
  `start_pose` that points the wrong way by half a turn often stays wrong: in 15 of 40 runs of `turns`.
- A vehicle that stands still shows GPS no heading, but the filters do not know that it stands and slowly become too
  sure. With GPS and gyro alone, 60 s of driving and then a stop, the heading was right in all 40 runs after 10 minutes.
  After 60 minutes it pointed backwards in 8 of 40, with a small claimed error. The position stays right.
- Without any fix, the claims are only a rough guide once the heading is uncertain by more than about half a turn.
- With beacons without identity, the start needs two fixes that agree and at most 80 beacons in reach. Beacons
  only about 10 m apart can get mixed up at the start: with 75 beacons in a square of 80 m, 2 of 100 runs settled at a
  wrong place.
