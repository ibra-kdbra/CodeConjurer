#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "crew/pool.hpp"

/// The tests never rely on timing to be correct. They force an order with gates, and ctest ends a test that hangs.

/// Opens after a number of arrivals and stays open.
class Gate {
public:
    explicit Gate(std::size_t arrivals = 1) : missing_(arrivals) {}

    void arrive() {
        const std::lock_guard lock(mutex_);
        if (missing_ > 0 && --missing_ == 0) opened_.notify_all();
    }
    void wait() {
        std::unique_lock lock(mutex_);
        opened_.wait(lock, [this] { return missing_ == 0; });
    }
    void arrive_and_wait() {
        arrive();
        wait();
    }

private:
    std::mutex mutex_;
    std::condition_variable opened_;
    std::size_t missing_;
};

/// Keeps workers of a pool busy until release(), or until its own end if a test stops early.
class Hold {
public:
    explicit Hold(crew::Pool& pool, std::size_t workers = 1) : gates_(std::make_shared<Gates>(workers)) {
        // The jobs share the gates, because they may still be on their way out when this object is gone.
        for (std::size_t i = 0; i < workers; ++i)
            pool.post([gates = gates_] {
                gates->begun.arrive();
                gates->released.wait();
            });
        gates_->begun.wait();
    }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
    ~Hold() { release(); }

    void release() { gates_->released.arrive(); }

private:
    struct Gates {
        explicit Gates(std::size_t workers) : begun(workers) {}
        Gate begun;
        Gate released;
    };
    std::shared_ptr<Gates> gates_;
};

/// Waits for a state that another thread is about to reach and that cannot be observed otherwise.
template <class Condition>
void wait_until(Condition condition) {
    while (!condition()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

inline crew::Options options(crew::Count threads, crew::Count capacity = crew::unlimited) {
    crew::Options result;
    result.threads = threads;
    result.capacity = capacity;
    return result;
}

/// Counts what happens to a callable on its way.
struct Travels {
    int copies = 0;
    int moves = 0;
};
class Traveller {
public:
    explicit Traveller(Travels& travels) : travels_(&travels) {}
    Traveller(const Traveller& other) : travels_(other.travels_) { ++travels_->copies; }
    Traveller(Traveller&& other) noexcept : travels_(other.travels_) { ++travels_->moves; }
    Traveller& operator=(const Traveller&) = delete;
    int operator()() const { return 42; }

private:
    Travels* travels_;
};

/// The message of the exception that `action` ends with.
template <class Exception, class Action>
std::string message_of(Action&& action) {
    try {
        action();
    } catch (const Exception& error) {
        return error.what();
    }
    return "(no exception)";
}
