// The exceptions of the library. Each situation has its own type, so that it can be caught separately.
#pragma once

#include <stdexcept>
#include <string>

namespace background {

// Ends a task that was asked to stop. Also thrown by Handle::get() for a task that was cancelled.
class Cancelled : public std::runtime_error {
public:
    Cancelled() : std::runtime_error("the task was cancelled") {}
    explicit Cancelled(const std::string& name) : std::runtime_error("the " + name + " was cancelled") {}
};

// The pool is shutting down or gone and accepts nothing more.
class PoolClosed : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The highest number of waiting tasks is reached.
class QueueFull : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A task tried to wait for its own pool. The worker that would have to do the work can be the one that waits.
class WaitInsideTask : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

// The result of a task, or one of its callbacks, was requested a second time.
class AlreadyRequested : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

// Pool::dispatch() was called by a second thread, by a task, or by a callback.
class WrongDispatch : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

}  // namespace background
