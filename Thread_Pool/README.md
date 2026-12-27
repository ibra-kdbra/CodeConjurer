# crew: a thread pool for many short jobs

A header-only C++17 library. A `crew::Pool` starts a fixed number of threads, runs callables on them, gives results and
exceptions back, waits, runs loops in parallel and ends cleanly. It needs the standard library and the thread library of
the platform, nothing else.

```cpp
#include <crew/pool.hpp>
#include <iostream>

int main() {
    crew::Pool pool;                                          // one thread per hardware thread
    std::future<int> answer = pool.submit([] { return 6 * 7; });
    std::cout << answer.get() << "\n";                        // prints 42
}                                                             // finishes queued jobs and ends the threads
```

## Use it in a project

With CMake 3.16 or newer, install the library once and find it from the other project:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local
```

```cmake
find_package(crew 1.0 REQUIRED)                    # with -DCMAKE_PREFIX_PATH=~/.local if needed
target_link_libraries(my_program PRIVATE crew::crew)
```

Or copy this directory into the project and write `add_subdirectory(crew)` instead of `find_package`. The target
`crew::crew` brings the include path, C++17 and the thread library with it. Without CMake, `-I include -pthread` is enough for
GCC and Clang.

## One example per feature

Everything is included by `crew/pool.hpp`. The snippets belong into a function, and the comments show what they print.

### Results, arguments, exceptions

```cpp
crew::Pool pool(4);

std::future<int> sum = pool.submit([](int a, int b) { return a + b; }, 20, 3);
std::cout << sum.get() << "\n";                                            // prints 23

auto broken = pool.submit([] { throw std::runtime_error("no such file"); });
try {
    broken.get();
} catch (const std::runtime_error& error) {
    std::cout << error.what() << "\n";                                     // prints no such file
}
```

Callables and arguments are stored by value, like those of `std::thread`; `std::ref` passes a reference. Both may be
move-only. A temporary is never copied, a named callable once. The result can be a value, something that can only be
moved, a reference or `void`. When the future is ready, the callable and what it captured are already destroyed.

An empty `std::function` or a null pointer is refused at once with `crew::EmptyJob`.

### Jobs without a result

`post` is cheaper than `submit`, because there is no future. Exceptions go to a handler:

```cpp
crew::Options options;
options.threads = 2;
options.on_exception = [](std::exception_ptr error) {
    try {
        std::rethrow_exception(error);
    } catch (const std::exception& e) {
        std::cout << "a job failed: " << e.what() << "\n";
    }
};
crew::Pool pool(options);
pool.post([] { throw std::runtime_error("disk full"); });                  // prints a job failed: disk full
pool.wait_idle();
```

The handler runs on the thread of the job, possibly on several at once. Without a handler, or if the handler throws, the first
exception is kept until `pool.take_exception()` fetches it; later ones are dropped as long as one is kept. No exception ends
the process or a worker.

### A follow-up

`crew::followed_by` ties a second callable to a job. It runs right after the job on the same thread and receives a
`crew::Outcome` with the value or the exception, so it runs even if the job failed.

```cpp
crew::Pool pool(2);
auto parse = [](const std::string& text) { return std::stoi(text); };
auto report = [](crew::Outcome<int> outcome) {
    return outcome ? "number " + std::to_string(outcome.value()) : std::string("not a number");
};
std::cout << pool.submit(crew::followed_by(parse, report), "17").get() << "\n";    // prints number 17
std::cout << pool.submit(crew::followed_by(parse, report), "x").get() << "\n";     // prints not a number
```

The pair is one new job and works with every way to submit. What the follow-up returns or throws is the result.

### Waiting for everything

```cpp
crew::Pool pool(2);
std::atomic<int> count{0};
for (int i = 0; i < 100; ++i)
    pool.post([&] {
        ++count;
        pool.post([&] { ++count; });   // jobs may submit jobs
    });
pool.wait_idle();
std::cout << count << "\n";                                                // prints 200

pool.post([] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); });
std::cout << pool.wait_idle_for(std::chrono::milliseconds(1)) << "\n";     // prints 0
```

Any number of threads can wait at the same time. A job cannot wait for its own pool to become idle; that throws
`crew::WaitsForItself`.

### Waiting for a future inside a job

If every worker waits with `future.get()` for a job that is still in the queue, nothing goes on for ever. **Inside a job, use
`pool.await(future)`**: it runs other queued jobs until the future is ready. So divide and conquer works even with one thread:

```cpp
crew::Pool pool(1);
std::function<long(long, long)> sum = [&](long first, long last) -> long {
    if (last - first == 1) return first;
    const long middle = first + (last - first) / 2;
    auto left = pool.submit(std::cref(sum), first, middle);
    auto right = pool.submit(std::cref(sum), middle, last);
    return pool.await(left) + pool.await(right);
};
std::cout << pool.submit(std::cref(sum), 0, 10000).get() << "\n";          // prints 49995000
```

The other jobs run on top of the waiting one, on the same stack. Two consequences: do not hold a lock across `await` that
another job could need, and do not let a job wait for one that is itself in the middle of an `await`, because it may
lie further down on the same stack.

### A queue with a limit

```cpp
crew::Options options;
options.threads = 1;
options.capacity = 2;                  // jobs that may wait; running jobs do not count
crew::Pool pool(options);

std::promise<void> gate;
std::promise<void> begun;
pool.post([&] { begun.set_value(), gate.get_future().wait(); });
begun.get_future().wait();             // the only worker is busy now
pool.post([] {});
pool.post([] {});                      // full
std::cout << pool.try_post([] {}) << "\n";                                 // prints 0
std::cout << pool.post_for(std::chrono::milliseconds(1), [] {}) << "\n";   // prints 0
gate.set_value();
pool.post([] {});                      // waits for room if there is none
```

| | queue is full | returns |
|---|---|---|
| `post`, `submit` | wait for room | nothing; a future |
| `try_post`, `try_submit` | do not wait | whether the job was taken; an optional future |
| `post_for`, `submit_for` | wait for a limited time | the same |

If one of the last four reports that the job was not taken, the callable and its arguments are untouched and can be used
again. **Jobs that `post` or `submit` to their own pool never wait and may exceed the capacity**, because a pool whose
workers all wait for room would stand still. The other four respect the capacity in every case.

### Parallel loops

```cpp
crew::Pool pool(4);
std::vector<double> roots(1000);
pool.parallel_for(0, roots.size(), [&](std::size_t i) { roots[i] = std::sqrt(static_cast<double>(i)); });
std::cout << roots[144] << "\n";                                           // prints 12

std::atomic<long> total{0};
pool.parallel_blocks(1, 1001, [&](int first, int last) {                   // whole blocks: first <= i < last
    long part = 0;
    for (int i = first; i < last; ++i) part += i;
    total += part;                                                         // touched once per block
});
std::cout << total << "\n";                                                // prints 500500
```

Both return when all calls have ended, so the body can use local variables by reference. The calling thread works, too;
therefore loops can be nested, can be used inside jobs, and make progress on a busy pool. A last argument sets the size of a
block; without it there are about eight blocks per thread. If a body throws, blocks that have not started are skipped, and
the first exception is thrown to the caller when the others have ended. Any integer type works up to its limits; two ends of
different types that no common type can hold, such as `-1` and `v.size()`, are refused with `std::invalid_argument`.

### The end

```cpp
crew::Pool pool(1);
std::promise<void> gate;
std::promise<void> begun;
pool.post([&] { begun.set_value(), gate.get_future().wait(); });
begun.get_future().wait();
auto unwanted = pool.submit([] { return 1; });
std::thread closing([&] { std::cout << pool.discard() << " discarded\n"; });
try {
    unwanted.get();
} catch (const crew::JobDiscarded&) {
    std::cout << "never ran\n";                                            // prints never ran
}
gate.set_value();
closing.join();                                                            // prints 1 discarded
```

`finish()` runs all queued jobs, `discard()` throws them away and only waits for the running ones. After either, all
threads are joined. **The destructor does the same as `finish()`.** Both may be called repeatedly and by several threads, and
`discard()` overrules a `finish()` that is still waiting.

While `finish()` waits, jobs of the pool may still submit jobs, and those run, too. Everybody else gets `crew::PoolClosed`,
also threads that were waiting for room in the queue.

### Settings

| `crew::Options` | Default | Meaning |
|---|---|---|
| `threads` | `crew::automatic` | 1 to 4096; automatic is one per hardware thread |
| `capacity` | `crew::unlimited` | jobs that may wait in the queue |
| `on_exception` | none | receives exceptions of jobs without a future |
| `on_thread_start` | none | runs first on every new thread, with its number from 0; for example to name it |
| `start_thread` | `std::thread` | starts the threads, for example with another signal mask |

Zero, negative and absurd numbers throw `std::invalid_argument`; they are looked at before they are converted, so `-1` does
not become a huge number. If the system refuses a thread, the constructor ends those already running and throws.

`thread_count()`, `queued()`, `running()` and `waiting()` (threads blocked in a member function) can be called at any
time. They are snapshots.

## Guarantees

| Subject | Guarantee |
|---|---|
| Order | With one thread, jobs start in the order in which a thread submitted them, except those that `await` runs earlier. With several threads they are started in that order, but nothing is promised about which one ends first. |
| Distribution | One queue for all threads: no job waits while a thread is free, however long the others take. Idle threads sleep. |
| Acceptance | If a submission throws, the job was not taken. An accepted job runs exactly once, unless `discard()` throws it away. |
| Exceptions | They reach the future, the handler or `take_exception()`. The pool goes on. |
| Visibility | What jobs wrote is visible to whoever returns from `get`, `await`, `wait_idle`, a loop or a shutdown that waited for them. |
| Destruction | A callable is destroyed before its future becomes ready and before `wait_idle` returns. |
| Shutdown | Finishes queued jobs, or discards and counts them; futures of discarded jobs throw `crew::JobDiscarded`. |
| Inside a job | Submitting, loops, `await` and the observers work. `wait_idle`, `finish` and `discard` throw `crew::WaitsForItself` and change nothing. |
| Locks | Jobs, follow-ups, handlers and destructors of captured objects never run while the pool holds its lock, so all of them may call the pool. |

## If you know pools with a separate start

| There | Here |
|---|---|
| create an empty pool, then start it with a number of threads | `crew::Pool pool(4);` It is ready when the constructor returns. |
| add a job without a result | `pool.post(job);` or `pool.submit(job)` to get the result |
| add a job with a second callable that runs afterwards | `pool.post(crew::followed_by(job, after));` where `after` takes a `crew::Outcome` |

## Example programs

They are built by default (`-DCREW_BUILD_EXAMPLES=OFF` leaves them out) and also run as tests.

```console
$ crew_first_steps
digit sum of 9876: 30
another digit sum: 3
the job failed: negative number: -5
another digit sum: 12
result 10
no result

$ crew_count_primes
prime numbers below 1000000: 78498 (serial), 78498 (parallel)

$ crew_bounded_queue
processed: 500, never more than 8 waiting: yes
second batch: every accepted job was processed or discarded: yes
```

## Benchmark

`build/crew_benchmark [repetitions]` compares the pool with other ways to do the same work. All variants compute the same
number and are checked. The results below are from a virtual machine with 4 virtual processors (Intel Xeon, 2.1 GHz) under
Linux that was **busy with other work at the time**: other programs used about 70 % of the processor time during the run.

```console
$ crew_benchmark 15
compiler: GCC 13.3.0
hardware threads: 4, pool: 4 threads
repetitions: 15

20000 jobs of a few ns            median   fastest   slowest  (ms)
  plain loop                        0.15      0.15      0.31
  pool, parallel_for                0.15      0.15      5.98
  pool, post and wait_idle          8.42      1.78     41.42
  pool, submit and get             27.51     14.42     34.12
  std::async                      607.12    540.42    845.32
  one std::thread per job         607.07    466.31    766.65

5000 jobs of a few us             median   fastest   slowest  (ms)
  plain loop                       19.98     18.41     22.03
  pool, parallel_for               12.61      9.60     18.80
  pool, post and wait_idle         12.76     10.74     23.88
  pool, submit and get             12.90     12.36     17.20
  std::async                      176.08    160.50    227.79
  one std::thread per job         197.24    163.73    388.12

sum of 50 million numbers         median   fastest   slowest  (ms)
  plain loop                       27.52     27.06     28.54
  pool, parallel_blocks            13.55      9.22     17.60
  std::async, one per thread       10.85      8.99     15.44
```

What can be read from this:

- The pool is far slower than a plain loop if every job is tiny and submitted on its own: 8 ms instead of 0.15 ms. `submit` costs
  more than `post`. With `parallel_for`, which hands over whole blocks, the difference disappears.
- A thread per job, or `std::async` with the launch policy `async`, is much slower than the pool: 20 to 70 times for the tiny
  jobs and more than 10 times for the medium ones.
- For the sum, one `std::async` per thread was a little faster than `parallel_blocks`. With a few big pieces of work a pool has
  no advantage.
- It does **not** show how much faster several threads can be than one, because most of the machine was in use. Run the
  program on your own machine for that.

## Tests

```sh
cmake -S . -B build && cmake --build build
ctest --test-dir build --output-on-failure   # with CMake before 3.20: cd build && ctest
```

The tests use GoogleTest; if it is not installed, CMake downloads it. They force the order of events with gates instead of
relying on timing, and time limits only end a test that hangs. The one exception measures that an idle pool uses no
processor time.

They cover every feature above, and among others 40,000 rounds of "submit one, wait for it" against lost wake-ups, 3,000
creations and destructions of pools in different states, a thread that the system refuses (simulated with `start_thread`),
and mixed operations from four threads with a shutdown at a random moment. One test installs the library and uses it from
another project, with `find_package` and with `add_subdirectory`.

They pass with AddressSanitizer and UndefinedBehaviorSanitizer, and with ThreadSanitizer without suppressions:

```sh
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS=-fsanitize=thread
```

A program of your own may get a report from ThreadSanitizer when it reads the message of an exception out of a future with
GCC's standard library. That is not a race: the reference count of an exception is kept inside the precompiled `libstdc++`,
which the tool cannot see. A program that consists of a `std::promise` and a `std::thread` shows the same report.

## Limits

- There are no priorities, a running job cannot be cancelled, and the number of threads is fixed.
- All threads share one queue and one lock. That is fair and simple, but jobs of far less than a microsecond cost more to hand
  over than to run; put them into a parallel loop or into bigger jobs.
- Every job that is started inside `await` adds to the stack of its thread until it ends. In divide and conquer the depth
  follows the depth of the recursion. But if very many queued jobs all `await` one and the same future, they pile up:
  20,000 such jobs on one thread with 8 MB of stack ended well, 100,000 overflowed the stack.
- `await` learns from the pool when one of its jobs has ended. If the future belongs to something else and there is nothing to run
  meanwhile, it looks once per millisecond.
- The destructor must not run on a thread of the pool itself.
