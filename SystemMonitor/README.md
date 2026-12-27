# monitor

A system monitor for the Linux terminal. One screen shows what the computer is, how busy its processors and its memory
are, and which processes are responsible. The same values can be written as text or JSON for scripts. It needs no
privileges and no library beyond the C++ one, and changes nothing unless you ask it to send a signal.

```
┌─ box ────────────────────────────────────────────────────────────────────────────────────┐
│ System  Ubuntu 24.04.5 LTS                   Kernel  6.18.44                             │
│ Up      02:52:22                             Load    9.11 10.00 9.87                     │
│ Tasks   5 processes, 2 running                                                           │
│ CPU     [███████████████████████████████████████████████████████] 100.0%  4 cores        │
│ Memory  [█████████                                              ]  16.1%  2.5G of 15.7G  │
│ Swap    [                                                       ]      -  none           │
├─ 5 processes ──────────────────────────────────────────────────────────────── every 1 s ─┤
│     PID USER     S  CPU%  ▼MEM  MEM%     TIME      AGE COMMAND                           │
│       4 root     S   0.0 68.8M   0.4 00:00:00 00:00:05 /usr/bin/python3 -c 'import time… │
│       3 nobody   R  62.9  8.8M   0.1 00:00:03 00:00:05 /usr/bin/python3 -c 'while sum(r… │
│       1 root     R   0.0  4.9M   0.0 00:00:00 00:00:05 monitor                           │
│       6 root     S   0.0  1.7M   0.0 00:00:00 00:00:05 'my tool' 3600                    │
│       5 7005     S   0.0  1.7M   0.0 00:00:00 00:00:05 sleep 3600                        │
│                                                                                          │
│                                                                                          │
└──────────────────────────────────────────────────────────────────────────────────────────┘
q end  h help  / filter  cmtapu sort  x signal  Space pause  1 cores  +- speed
```

(In a container with five processes, on a computer that is busy with other things.)

## Build

A C++17 compiler and CMake 3.16 or newer are enough. GoogleTest is needed only for the tests; without it they are left
out with a warning. Nothing is downloaded.

```
sudo apt install g++ cmake libgtest-dev
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build        # monitor and its manual page
```

## Use

`build/monitor` fills the terminal and is renewed every second. `q` ends it, `h` shows the keys.

| Key | Action |
|---|---|
| `q`, Esc, Ctrl-C | end |
| Up, Down, `k`, `j`, PageUp, PageDown, Home, End | move the selection; it follows the process, not the line. Up on the first line removes it |
| Left, Right | move long command lines; a mark at the left shows that something is hidden there |
| `c` `m` `t` `a` `p` `u` | sort by CPU, memory, processor time, age, number, user; the same key again reverses the order |
| `/` | filter while typing; Enter keeps the filter, Esc removes it |
| `1` | one bar for all cores, or one per core |
| `+` `-` | shorter, longer interval |
| Space | stop and continue the refresh |
| `x` | send a signal to the selected process: a question names number, user and command; `y` sends TERM, `k` sends KILL, every other key sends nothing |
| `h`, `?` | help |

With `--once` the program writes one picture and ends. It does the same if its output is not a terminal, so
`monitor | head` works. Lines are never cut.

```
$ monitor --once --sort cpu
Host      box                        OS      Ubuntu 24.04.5 LTS
Kernel    6.18.44                    Up      00:15:48
CPU       100.0%  (4 cores)          Load    8.88 7.11 4.20
Memory    3.6G of 15.7G (22.6%)      Swap    none
Processes 5, running 2

    PID USER     S  CPU%    MEM  MEM%     TIME      AGE COMMAND
      6 nobody   R  57.6   8.6M   0.1 00:00:01 00:00:03 /usr/bin/python3 -c 'while sum(range(100000)): pass'
      1 root     R   0.0   4.1M   0.0 00:00:00 00:00:03 monitor --once --sort cpu
      7 root     S   0.0  68.6M   0.4 00:00:00 00:00:03 /usr/bin/python3 -c 'import time; x = bytearray(60 << 20); time.sleep(3600)'
      8 7005     S   0.0   2.0M   0.0 00:00:00 00:00:03 sleep 3600
      9 root     S   0.0   2.0M   0.0 00:00:00 00:00:03 'my tool' 3600
```

| Option | Meaning (default) |
|---|---|
| `-d`, `--interval SECONDS` | time between two pictures, 0.1 to 3600 (1) |
| `-s`, `--sort COLUMN` | `cpu`, `mem`, `time`, `age`, `pid`, `user`, `command`; `-COLUMN` reverses the order (`mem`) |
| `-u`, `--user NAME` | only processes of this user, by name or number |
| `-f`, `--filter TEXT` | only processes whose command contains the text, without regard to case |
| `-n`, `--lines N` | highest number of processes in the output, 0 for all (10, with `--json` all) |
| `--once`, `--json` | one picture as text, or as a JSON object in one line |
| `--count N` | end after N pictures; also with `--once` and `--json` |
| `--per-core` | one bar or line per core |
| `--irix`, `--solaris` | CPU% of a process relative to one core, or to all cores together (`--irix`) |
| `--ascii`, `--no-color` | frames only from ASCII characters; no colours, like the variable `NO_COLOR` |
| `--proc DIR`, `--etc DIR`, `--cgroup DIR` | other directories instead of `/proc`, `/etc` and `/sys/fs/cgroup`, for example a saved state |
| `-h`, `--help`, `--version` | |

The status is 0 after a normal end, which includes Ctrl-C and SIGTERM; 1 if `/proc` cannot be read, the output cannot be
written or the terminal has disappeared; 2 after wrong use or in a terminal that cannot show the picture.

### JSON

```
$ monitor --json -f 'sleep 3600'
{"time":1798371973.272,"host":"box","os":"Ubuntu 24.04.5 LTS","kernel":"6.18.44","uptime_seconds":1125.60,"cpu":{"percent":100.0,"cores":[100.0,100.0,100.0,100.0]},"load":[12.15,8.88,5.36],"memory":{"total":16868569088,"used":3793301504,"available":13075267584},"swap":{"total":0,"used":0},"limits":{"cores":null,"memory":null,"memory_used":null},"process_count":5,"running_count":2,"processes":[{"pid":1,"ppid":0,"user":"root","uid":0,"state":"R","cpu_percent":0.0,"rss":4321280,"cpu_seconds":0.00,"age_seconds":3.55,"name":"monitor","args":["monitor","--json","-f","sleep 3600"]},{"pid":8,"ppid":1,"user":"7005","uid":7005,"state":"S","cpu_percent":0.0,"rss":2142208,"cpu_seconds":0.00,"age_seconds":3.52,"name":"sleep","args":["sleep","3600"]}]}
```

Memory is in bytes and times are in seconds. `rss` is the memory of a process, `cpu_percent` its processor use. `limits`
contains what a container may use. A value that could not be determined is `null`. Bytes that are not valid UTF-8 are
written as `\udc80` to `\udcff`, one for each byte; `os.fsencode()` in Python gives the original bytes back.

## What the numbers mean

A tick is the unit in which the kernel counts processor time, usually 1/100 s. A value that cannot be determined is shown
as `-`, never as 0.

| Value | Source | Meaning |
|---|---|---|
| System | `/etc/os-release`, `/usr/lib/os-release` | `PRETTY_NAME`, else `NAME` and `VERSION` |
| Up, Load | `/proc/uptime`, `/proc/loadavg` | time since the start; average number of processes that run or wait for a disk, over 1, 5 and 15 minutes |
| Tasks | `/proc` | processes that exist now, and those of them in state `R` |
| CPU, cores | `/proc/stat` | share of the time in which the processors were busy, see below |
| Memory | `/proc/meminfo` | `MemTotal - MemAvailable`: the memory that is not available for programs any more. The file cache does not count as used. Kernels without `MemAvailable`: `MemFree + Buffers + Cached + SReclaimable - Shmem` is taken for it |
| Swap | `/proc/meminfo` | `SwapTotal - SwapFree` |
| Limits | `cpu.max`, `memory.max`, `memory.current` | cores and memory of the container (cgroup v2), if they are limited |
| USER | `/proc/PID/status` | the effective user, by its name in the user database, else its number |
| S | `/proc/PID/stat` | `R` running, `S` sleeping, `D` waiting for a device, `T` stopped, `Z` ended but not yet collected by its parent, `I` idle kernel thread |
| CPU% | `/proc/PID/stat` | processor time between two pictures, divided by the real time between them. 100 % is one whole core |
| MEM, MEM% | `/proc/PID/status` | memory that is really in use (resident), not the address space the process has reserved |
| TIME | `/proc/PID/stat` | processor time since the start of the process |
| AGE | `/proc/PID/stat` | time since the start of the process |
| COMMAND | `/proc/PID/cmdline` | the arguments, quoted where a shell would need it; `[name]` for kernel threads and others without arguments |

`K`, `M`, `G` are powers of 1024. Times are written as `HH:MM:SS`, with days in front from one day on: `4d 15:06:40`.

**Processor use is a difference.** `/proc/stat` counts the ticks since the start of the computer. Two readings:

```
     user nice system idle iowait irq softirq steal guest guest_nice
cpu  1000    0    500 8000    100   0      50     0     0          0
cpu  1150    0    550 8180    110   0      60     0    40          0
```

Between them the processors were busy for 150 + 50 + 10 = 210 ticks (user, nice, system, irq, softirq, steal) and idle for
180 + 10 = 190 ticks (idle, iowait). That is 210 of 400, so 52.5 %. The guest time is already contained in the user time. One
reading alone would only tell the average since the start, here 17.5 %. This is why the first picture has no CPU value; it
follows after a quarter of a second, and `--once` measures for half a second, or for the interval if you give one.

A process is recognised by its number and its start time, because Linux uses numbers again. A process that is seen for the
first time shows its average since its start, or nothing if it is younger than half a second. In a saved state no time
passes: every process keeps that average, and the processors have no value.

## Terminals

- The size may change at any time. From 80 x 24 on normally everything is visible. With less width the columns AGE, TIME, MEM%, S and
  USER disappear in this order, then CPU% (or MEM, if the table is sorted by CPU). With less height, or below 30 columns, the
  upper part becomes one line. The smallest usable size is 20 x 5.
- Text from other programs is never interpreted: control characters are shown as symbols (`␛`), invalid bytes as `�`, and
  characters that change the direction of writing by their number (`<U+202E>`). In a locale without UTF-8 everything outside
  ASCII becomes `?`.
- The terminal is given back in good order after every end, also by a signal or an error, and while the program is stopped
  with Ctrl-Z. KILL from outside leaves no time for it; the command `reset` helps then.
- `TERM` has to name a terminal that can place its cursor. For others there is `--once`.

## How it is built

```
src/proc     reads and understands the files of the kernel; sends signals
src/model    computes percentages, ages and the order of the table from two readings
src/report   text and JSON
src/screen   draws a state into a picture in memory; what the keys do
src/term     a small terminal library: characters and their width, pictures, keys, the terminal itself
```

Only `src/term/session.cpp` touches a terminal, and drawing is a function of state and size. So nearly everything can be
tested in memory. The control sequences are written by the program itself: those of ECMA-48 and a few extensions that
current terminals have in common, such as the second screen and 256 colours. Only what has changed between two pictures is sent. A changed line with emoji or combined characters is sent
completely, because terminals disagree about the width of these characters.

The tests use directories that look like `/proc`, with content and time under their control, and run the program in a
pseudo-terminal whose output a small terminal model interprets. A few look at the running system: a child process that uses
a core, one that reserves 1 GiB and uses 20 MiB, processes that end while they are read. `tests/pitfalls.txt` lists mistakes
that are easy to make in such a program, with the tests that find them.

Measured on a virtual machine with 4 cores: 1.0 % of one core with 520 processes and the default interval; 86 ms of
processor time per picture with 5100 processes.

## Limits

- Linux only. No values of graphics cards, disks or networks.
- Compared with `top` and `htop`: no threads, no tree, no nice values, no configuration file. In return the output for
  scripts has a fixed form, and saved states can be looked at.
- A process that starts and ends between two pictures is not seen, and its processor time appears only in the total.
- CPU% has the resolution of a tick: with an interval of 0.1 s the steps are 10 %.
- In a container, processor and memory are usually those of the whole computer; the limits of the
  container are shown next to them.
