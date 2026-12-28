// Work that may take long happens beside the thread that draws and reads keys.
#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace model {

class Background {
public:
    // Every piece of work gets its own thread, and `when_done` is called there at its end.
    static Background threads(std::function<void()> when_done);
    // Everything happens at once in the calling thread, so tests are deterministic.
    static Background immediate() { return Background(false, {}); }

    void run(std::function<void()> work) const;
    bool uses_threads() const { return uses_threads_; }

private:
    Background(bool uses_threads, std::function<void()> when_done)
        : uses_threads_(uses_threads), when_done_(std::move(when_done)) {}

    bool uses_threads_;
    std::function<void()> when_done_;
};

// The result of such work. If it is thrown away before the work has ended, the work goes on, but nobody waits for it:
// a thread that hangs in the system cannot be ended and must not hold the program.
template <typename Result>
class Pending {
public:
    Pending() = default;

    static Pending start(const Background& background, std::function<Result()> work) {
        Pending pending;
        pending.shared_ = std::make_shared<Shared>();
        background.run([shared = pending.shared_, work = std::move(work)] {
            Result result = work();
            const std::lock_guard<std::mutex> lock(shared->mutex);
            shared->result = std::move(result);
            shared->ready.notify_all();
        });
        return pending;
    }

    bool active() const { return shared_ != nullptr; }

    // The result, if there is one until then. Afterwards this object is not active any more.
    std::optional<Result> take(std::chrono::steady_clock::time_point until = {}) {
        if (!shared_) return std::nullopt;
        std::unique_lock<std::mutex> lock(shared_->mutex);
        if (!shared_->ready.wait_until(lock, until, [&] { return shared_->result.has_value(); })) return std::nullopt;
        std::optional<Result> result = std::move(shared_->result);
        lock.unlock();
        shared_.reset();
        return result;
    }

private:
    struct Shared {
        std::mutex mutex;
        std::condition_variable ready;
        std::optional<Result> result;
    };
    std::shared_ptr<Shared> shared_;
};

}  // namespace model
