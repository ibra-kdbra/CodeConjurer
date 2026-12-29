# ofxAsync

An addon for [openFrameworks](https://openframeworks.cc) that runs functions in the background, so that `update()` and
`draw()` stay fast. A task can be cancelled, and its result or its error arrives in the main thread, where the state of the
app and the graphics context can be used safely.

The work is done by a small library of header files, `background.h`, in C++17 with nothing but the standard library. It can
be used without openFrameworks. The addon connects it with the events and the log of the app.

## In an openFrameworks app

Put this directory with the name `ofxAsync` into `addons/` of openFrameworks, and write `ofxAsync` into the file
`addons.make` of the app.

```cpp
#include "ofMain.h"
#include "ofxAsync.h"

#include <fstream>

class ofApp : public ofBaseApp {
    ofxAsync::Handle<std::vector<float>> loading;
    std::vector<float> heights;  // for draw()
    std::string message = "loading";

    void setup() override {
        loading = ofxAsync::submit([](ofxAsync::Token token) {
            // This runs in the background.
            std::ifstream file("heights.txt");
            if (!file) throw std::runtime_error("heights.txt cannot be read");
            std::vector<float> values;
            for (float value; file >> value;) {
                token.throwIfStopRequested();
                values.push_back(value);
            }
            return values;
        }, "loading");

        // And these in the main thread, once per frame. Exactly one of them is called.
        loading.onSuccess([this](std::vector<float> values) { heights = std::move(values); });
        loading.onFailure([this](std::exception_ptr error) { message = ofxAsync::messageOf(error); });
        loading.onCancel([this] { message = "cancelled"; });
    }

    void keyPressed(int) override { loading.cancel(); }
};
```

Two rules keep an app free of crashes that appear only now and then:

- **No graphics inside a task.** Textures, images with a texture, shaders and all `ofDraw...` functions belong to the main
  thread. A task computes the data, and a callback puts them into a texture.
- **No variable that a task changes while `draw()` or `update()` reads it.** Return the value and store it in a callback.
  For a progress bar use `std::atomic`, as in the [example](example/src/ofApp.cpp).

The first task has to be submitted by the main thread, in `setup()` or later. Before that there is no window whose events
could call the addon.

### Tasks with a number

When only the task itself matters and not its result, a number is enough:

| Call | Effect |
|---|---|
| `int id = ofxAsync::run(f)` | starts `f`, which takes nothing or a token; the numbers count up from 1 |
| `ofxAsync::isRunning(id)`, `ofxAsync::exists(id)` | whether the task is waiting or running |
| `ofxAsync::stop(id)`, `ofxAsync::stop(id, false)` | asks the task to stop, with and without waiting for its end |
| `ofxAsync::stopAll()`, `ofxAsync::stopAll(false)` | the same for all tasks |
| `ofxAsync::waitFor(id)`, `ofxAsync::waitForAll()` | wait without asking to stop |
| `ofxAsync::update()` | runs the callbacks; the addon does this itself in every frame |

Numbers that do not exist, or not any more, are ignored. A task that is asked to stop, but goes on, counts as running until
it has really returned. Inside a task, the calls that wait for unfinished tasks throw `WaitInsideTask`, because they would
block a worker. All others are allowed, and so is `stop(id)` with the number of the task itself, which only asks.

### Tasks that expect an `ofThread*`

Functions that were written for a thread of openFrameworks are quickly adapted, because the token has the same abilities:

| With `ofThread* thread` | With `ofxAsync::Token token` |
|---|---|
| `while (thread->isThreadRunning())` | `while (!token.stopRequested())` |
| `thread->sleep(100)` | `token.sleepFor(std::chrono::milliseconds(100))`, which ends early when the task has to stop |
| `thread->lock()` around data for `draw()` | return the data, and store them in `onSuccess()` |

Not every task gets a thread of its own: tasks share the workers, see the next section.

### Settings and messages

`ofxAsync::setWorkers(n)` sets how many tasks can run at the same time; it has to come before the first task. Without it
there is one worker less than the processor has threads. Every task that never ends occupies a worker, so an app with such
tasks needs a larger number, or a `std::thread` of its own for them. `ofxAsync::setTimePerFrame(time)` limits the time for
callbacks in one frame; the rest follows in the next frames.

The addon writes to the log of openFrameworks with the module name `ofxAsync`: exceptions of tasks that nobody looks at,
and exceptions of callbacks. Neither ends the app.

When the app ends, after `exit()` of the app and while its window still exists, the addon asks all tasks to stop, waits for
them, and destroys the callbacks that have not run. If tasks are still running after one second, their names are logged.

Sometimes openFrameworks calls `exit()` so late that static objects are already destroyed: after `std::exit()`, and up to
version 0.12.0 also after `ofExit()` or the escape key in a program whose `main()` ends with `ofRunMainLoop()`. Then the addon
does the same a little earlier, before `exit()`, but logs no names. In both cases it accepts no new tasks afterwards: `run()`
and `submit()` throw `PoolClosed`, and the other calls find no tasks any more.

## Without openFrameworks

`background::Pool` has the same abilities. The callbacks run where `dispatch()` is called:

```cpp
#include "background.h"

#include <iostream>

int main() {
    background::Pool pool(2);  // at most two tasks at the same time

    // The result, taken directly.
    const auto sum = pool.submit([] { return 20 + 22; });
    std::cout << sum.get() << '\n';

    // The result for a callback.
    pool.submit([]() -> int { throw std::runtime_error("division by zero"); }, "division")
        .onSuccess([](int value) { std::cout << value << '\n'; })
        .onFailure([](std::exception_ptr error) { std::cout << "failed: " << background::messageOf(error) << '\n'; });
    while (pool.dispatch() == 0) std::this_thread::yield();  // an app does something useful between two calls

    // A task that ends when it is asked to.
    const auto endless = pool.submit([](background::Token token) {
        while (token.sleepFor(std::chrono::milliseconds(10))) {}
    });
    endless.cancelAndWait();
    std::cout << toString(endless.state()) << '\n';
}
```

```text
42
failed: division by zero
cancelled
```

It is enough to have `src/` in the include path and to link the threads (`-pthread`). After `cmake --install` it can also
be found by CMake: `find_package(background)` and `target_link_libraries(app background::background)`.

## Overview

**`Pool`** (in an app, the addon has the only one)

| Function | |
|---|---|
| `Pool(workers)`, `Pool(Settings{workers, maxWaiting})` | the number of workers, and how many tasks can wait for one (default: no limit) |
| `submit(f, name)` | starts a task and returns a `Handle<T>` for the result type `T` of `f`; the name is for messages |
| `dispatch()`, `dispatch(count)`, `dispatch(time)` | runs the callbacks that are due, all or up to a limit but at least one, and returns their number |
| `waitForAll()`, `waitForAllFor(time)` | wait for all tasks that were submitted before |
| `cancelAll()`, `cancelAllAndWait()` | ask all tasks to stop |
| `shutdown(mode)`, `shutdownFor(mode, time)` | accept no more tasks, and end; `Shutdown::cancel` asks all to stop, `Shutdown::finish` runs the waiting ones first |
| `close()` | what the destructor does: `shutdown()`, and destroy the remaining callbacks |
| `setErrorHandler(f)` | who gets the errors that nobody looks at; by default they are printed to standard error |
| `find(number)`, `runningTasks()` | the unfinished task with this number, or an empty handle; the names of the running tasks |
| `workers()`, `isInsideTask()` | the number of workers; whether the code that calls it is part of a task |

**`Handle<T>`** can be copied and used in every thread, also when the pool is gone

| Function | |
|---|---|
| `state()`, `isFinished()`, `name()`, `number()` | the states are `waiting`, `running`, `succeeded`, `failed` and `cancelled` |
| `wait()`, `waitFor(time)` | wait until the task is finished; with a limit, the result tells whether it is |
| `get()` | waits and returns the value, or throws the exception of the task, or `Cancelled` |
| `onSuccess(f)`, `onFailure(f)`, `onCancel(f)` | callbacks for the thread that dispatches |
| `cancel()`, `cancelAndWait()` | ask the task to stop; `cancel()` tells whether this was in time |
| `isCurrentTask()` | whether the code that calls it is part of this task |

**`Token`** is how the task learns about it: `stopRequested()` is as cheap as reading a variable, `throwIfStopRequested()`
leaves the task, and `sleepFor(time)` ends early.

**`ScopedTask`** ties a task to an object: its destructor asks the task to stop and waits for it. A task that uses members of
an object should not live longer than the object:

`background::ScopedTask scope = pool.submit(...);`

Exceptions: `Cancelled`, `PoolClosed`, `QueueFull`, `WaitInsideTask`, `AlreadyRequested`, `WrongDispatch`;
`std::invalid_argument` for empty functions and for less than one worker; `std::logic_error` for an empty handle; and
`std::system_error` if the system refuses to start the first worker. If it only refuses further ones, the tasks share those that
exist.

### Rules

- Tasks start in the order in which they were submitted. Callbacks run in the order in which the tasks have finished.
- The function, with everything it has captured, is destroyed before the task counts as finished. So is the value, if there is
  no handle and no callback that could ask for it. Otherwise it is destroyed together with the last handle, unless somebody
  takes it.
- Nothing is ever killed. A task that does not look at its token delays `cancelAndWait()`, the destructor of the pool and the
  end of the app until it returns.
- If `cancel()` was in time, the task does not end as `succeeded`: a value that it still returns is dropped. If it throws
  another exception, it ends as `failed`, so that real errors remain visible. A waiting task is finished at once and never runs.
- The result can be requested once, by `get()` or by `onSuccess()`. The second request throws `AlreadyRequested`.
- A callback that is added when the task has already finished runs in the next dispatch. The same is true for everything that
  callbacks add, so they cannot hold up a frame for ever.
- Callbacks are destroyed by the thread that dispatches, or that destroys the pool, and never by a worker. So they can hold
  objects that belong to the main thread.
- An exception of a callback comes out of `dispatch()`. The callbacks behind it stay for the next call.
- The first thread that calls `dispatch()` is the only one that may do it.
- If nobody has asked for the error of a failed task until the next dispatch, by `get()` or `onFailure()`, it goes to the error
  handler. Another thread than the one that dispatches can be too late with `onFailure()`; then both get the error.
- A task cannot wait for an unfinished task of its own pool, nor shut the pool down: that throws `WaitInsideTask`, always and
  not only when it would really block. It can submit tasks, cancel them without waiting, and give their handles away.

## Examples

[`example`](example/src/ofApp.cpp) is an app with a task that counts prime numbers and shows its progress, can be cancelled by a
key, a task that fails, and a grid that fills as the results of 48 tasks arrive. It needs openFrameworks.

[`console-example`](console-example/main.cpp) does the same as text, with the library alone:

```text
counting: 25 % 50 % 75 % 100 %
there are 25997 prime numbers below 300000
the endless task was cancelled
loading failed: the file does not exist
                                     ....+++#.
                                 .....++####++.....
                         .......++#++##########++++++.
                ...+.........+++###################+++.
            ......+++#######++######################+..
     #############################################++...
            ......+++#######++######################+..
                ...+.........+++###################+++.
                         .......++#++##########++++++.
                                 .....++####++.....
                                     ....+++#.
```

## Build and tests

openFrameworks builds the addon together with the app and does not use the CMake files. These are for the library, the console
example and the tests. Ubuntu 24.04 needs `cmake`, a compiler (`g++` or `clang++`) and `libgtest-dev`; without the last one CMake
downloads GoogleTest 1.14.0.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
./build/console-example
```

The tests decide with gates when a task goes on, and not by sleeping. Situations that depend on the moment are repeated 200
times and more, and leaving `main()` with tasks in all states is tested in as many new processes. With
`-DCMAKE_CXX_FLAGS=-fsanitize=thread` or `-fsanitize=address,undefined` they pass as well, without suppressions.

The addon layer and the example are tested with a **stand-in** for openFrameworks, `tests/standin`, which has only the few
functions they use. The real openFrameworks is not part of these tests. What was tried with it by hand:

- With the core of openFrameworks 0.12.0 and 0.12.1, without its parts for sound and video, on Ubuntu 24.04 with GCC 13: the
  example, and an app that ends by `ofExit()`, by the button of the window and by `std::exit()` while tasks are running. Both
  had a window on a virtual display (Xvfb). The callbacks ran between `update()` and `draw()`, and a texture that belonged to a
  callback which had not run was destroyed in the main thread while its window existed. Clang 18 compiles both with the headers
  of 0.12.1.
- openFrameworks 0.10.1 and 0.11.2 have the same event and log functions, but the addon does not compile with their headers and
  GCC 13: they define a namespace `std::filesystem`, which collides with the one of C++17. openFrameworks uses C++17 since
  version 0.12.0; an app with an older version has to select it itself, with a compiler for which these headers work.
- Other systems than Linux were not tried.

## How it works

A pool has one mutex, which protects its queue and the states of all its tasks. The code of the user never runs while it is
locked: no task, no callback, and no destructor of a captured object.

A worker is started when a task is submitted and all existing workers are busy, until the wanted number is reached. It takes the
oldest task, calls the function, and destroys it. Then it locks the mutex and decides about the final state. A cancel request sets
the token under the same mutex, so it comes either before this decision or after it, and `cancel()` can say which.

The copies of a handle share one object, and the task counts these objects. So it is known when nobody can ask for a value any
more, and a worker never destroys anything of the user after the task was finished.

If there is something to do for the main thread, the finished task goes into a list that is sorted by the order of the ends.
`dispatch()` takes what is there at its beginning; everything that comes later goes into a second list for the next time. Callbacks
that turn out to be useless, such as the one for success of a failed task, take the same way, because they have to be destroyed in
the right thread.

Each thread remembers of which tasks it is currently executing code. This is how a call that would wait inside a task is
recognized.

| File | Contents |
|---|---|
| `src/background.h` | `Pool`, `Handle`, `ScopedTask` |
| `src/background_token.h`, `background_errors.h` | `Token`, the exceptions |
| `src/background_task.h`, `background_engine.h` | one task, the pool behind the public classes |
| `src/ofxAsync.h`, `ofxAsync.cpp` | the layer for openFrameworks |

## Limits

- The errors of failed tasks are kept until the next dispatch. A program that never calls `dispatch()` has to look at them by
  `get()`, or they accumulate.
- `std::exit()` does not destroy local objects. With a pool that is a local variable, tasks could then run on while global objects
  are destroyed. A static pool, like that of the addon, is safe; only a task itself must not call `std::exit()`.
- A static object that was created after the first task is destroyed before the pool of the addon. A task that uses such an
  object needs a `ScopedTask`, or must have ended before `main()` ends.
- To destroy a pool, or a `ScopedTask` of the same pool, inside a task ends the program with a message: a worker cannot wait for
  itself, and a destructor cannot throw.
- Two pools whose tasks wait for each other can block for ever. This is not recognized.
- Errors that were not dispatched before the pool is destroyed are discarded together with the callbacks.
- In an app with several windows, the addon belongs to the window that was active when the first task was submitted, and it ends
  when this window is closed.
- `ofxAsync::run()` has 2147483647 numbers. When they are used up, it throws, and `ofxAsync::submit()` still works.
