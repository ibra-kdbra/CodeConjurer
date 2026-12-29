// How a task learns that it should stop.
#pragma once

#include "background_errors.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>

namespace background {

namespace detail {

using Clock = std::chrono::steady_clock;

// The end of a waiting time. Nothing means: no limit. Times of more than 30 years count as such, because adding them to
// the current time could exceed the range of the clock.
template <typename Rep, typename Period>
std::optional<Clock::time_point> endOf(std::chrono::duration<Rep, Period> time) {
    const double seconds = std::chrono::duration<double>(time).count();
    if (seconds > 1e9) return std::nullopt;
    if (!(seconds > 0)) return Clock::now();  // also "not a number"
    return Clock::now() + std::chrono::ceil<Clock::duration>(time);
}

template <typename Condition>
bool waitUntil(std::condition_variable& variable, std::unique_lock<std::mutex>& lock,
               const std::optional<Clock::time_point>& end, Condition condition) {
    if (end) return variable.wait_until(lock, *end, condition);
    variable.wait(lock, condition);
    return true;
}

class StopSignal {
public:
    bool isSet() const { return set_.load(std::memory_order_acquire); }

    void set() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            set_.store(true, std::memory_order_release);
        }
        changed_.notify_all();
    }

    bool waitUntil(const std::optional<Clock::time_point>& end) {
        std::unique_lock<std::mutex> lock(mutex_);
        return detail::waitUntil(changed_, lock, end, [this] { return isSet(); });
    }

private:
    std::atomic<bool> set_{false};
    std::mutex mutex_;
    std::condition_variable changed_;
};

}  // namespace detail

// A small object that can be copied and be used by any thread, also after the end of the task and of the pool.
class Token {
public:
    // A token without a task, which never asks to stop.
    Token() = default;
    explicit Token(std::shared_ptr<detail::StopSignal> signal) : signal_(std::move(signal)) {}

    // Reads one atomic variable, so it can be used in every round of a loop.
    bool stopRequested() const { return signal_ && signal_->isSet(); }

    // Leaves the task with the exception Cancelled if a stop was requested.
    void throwIfStopRequested() const {
        if (stopRequested()) throw Cancelled();
    }

    // Pauses. True if the whole time has passed, false as soon as a stop is requested.
    template <typename Rep, typename Period>
    bool sleepFor(std::chrono::duration<Rep, Period> time) const {
        const auto end = detail::endOf(time);
        if (signal_) return !signal_->waitUntil(end);
        detail::StopSignal never;
        return !never.waitUntil(end);
    }

private:
    std::shared_ptr<detail::StopSignal> signal_;
};

}  // namespace background
