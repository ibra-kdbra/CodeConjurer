#pragma once

#include <stdexcept>
#include <string>

namespace crew {

/// Thrown by a submission to a pool that is shutting down or has ended.
class PoolClosed : public std::runtime_error {
public:
    PoolClosed() : std::runtime_error("the pool does not take jobs any more") {}
};

/// Found in the future of a job that Pool::discard() threw away before it started.
class JobDiscarded : public std::runtime_error {
public:
    JobDiscarded() : std::runtime_error("the job was discarded before it started") {}
};

/// Thrown by a submission of an empty std::function or a null pointer.
class EmptyJob : public std::invalid_argument {
public:
    EmptyJob() : std::invalid_argument("the job is empty: a null pointer or a std::function without a target") {}
};

/// Thrown when a job waits for the end of its own pool or of all its jobs, itself included. That can never happen.
class WaitsForItself : public std::logic_error {
public:
    explicit WaitsForItself(const char* operation)
        : std::logic_error(std::string(operation) + " was called from a job of the same pool, which would wait forever") {}
};

} // namespace crew
