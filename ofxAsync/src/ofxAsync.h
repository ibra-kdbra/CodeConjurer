// Background tasks for openFrameworks. The work is done by the library in background.h; this file connects one pool with
// the events and the log of the application.
#pragma once

#include "background.h"
#include "ofMain.h"

namespace ofxAsync {

using background::AnyHandle;
using background::Cancelled;
using background::Handle;
using background::messageOf;
using background::PoolClosed;
using background::ScopedTask;
using background::State;
using background::Token;
using background::WaitInsideTask;

namespace detail {
background::Pool& pool();
int idOf(const AnyHandle& task);
}  // namespace detail

// Settings, for the main thread.

// How many tasks can run at the same time. Has to be called before the first task and throws std::logic_error later.
// Without it there is one worker less than the processor has threads.
void setWorkers(int count);

// No more callbacks are started in a frame after this time; the others follow in the next frames. At least one runs.
void setTimePerFrame(std::chrono::microseconds time);

// Tasks with a handle. The function takes nothing or a Token. The callbacks for its result, which are added to the
// handle, run in the main thread, once per frame.
// The first task has to come from the main thread, in setup() or later: before that there is no window whose events could
// call the addon. After the exit event of the application this throws PoolClosed.
template <typename F>
auto submit(F&& function, std::string name = {}) {
    return detail::pool().submit(std::forward<F>(function), std::move(name));
}

// Tasks with a number, which counts up from 1 and is never used again.
template <typename F>
int run(F&& function, std::string name = {}) {
    return detail::idOf(submit(std::forward<F>(function), std::move(name)));
}

// Whether the task is waiting or running. False for numbers that never existed.
bool isRunning(int id);
bool exists(int id);

// Ask one or all tasks to stop, and wait until they have done so. Inside a task, waiting for others throws
// WaitInsideTask. A task that stops itself only makes the request, also with `wait`.
void stop(int id, bool wait = true);
void stopAll(bool wait = true);

// Wait until one or all tasks have finished. Inside a task this throws WaitInsideTask.
void waitFor(int id);
void waitForAll();

// Runs the callbacks. The addon does this by itself in every frame.
void update();

}  // namespace ofxAsync
