#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

namespace verlet {

/// A fixed group of threads that work through numbered tasks together with the calling thread.
///
/// run() returns when all its tasks are finished, so no work is ever waiting when the pool is destroyed. If another
/// thread is still inside run(), the destructor waits until its tasks are finished.
/// Idle workers sleep. With one thread every task runs directly in the caller and no other thread exists.
///
/// run() may be called from several threads; the calls are carried out one after the other. A run() from inside a
/// task executes its tasks directly in that thread. Tasks may use another pool, but not in a circle: if tasks of pool A
/// run tasks on pool B and these run tasks on pool A again, both wait for each other for ever.
class TaskPool {
public:
    static constexpr unsigned max_threads = 256;

    /// Number of processors that the system reports, at least 1 and at most max_threads.
    static unsigned hardware_threads() noexcept;

    /// `threads` counts the calling thread too. Throws std::invalid_argument unless 1 <= threads <= max_threads, and
    /// std::system_error if the system does not allow that many.
    explicit TaskPool(unsigned threads);
    ~TaskPool();

    TaskPool(const TaskPool&) = delete;
    TaskPool& operator=(const TaskPool&) = delete;

    unsigned size() const noexcept { return static_cast<unsigned>(workers_.size()) + 1; }

    /// Calls task(0) ... task(count - 1), each exactly once, in any order and on any thread.
    ///
    /// If tasks throw, tasks that have not started yet are skipped, and the exception of the failed task with the
    /// lowest number is thrown here, once. The pool stays usable.
    template <class Task>
    void run(std::size_t count, Task&& task) {
        using Callable = std::remove_reference_t<Task>;
        run_erased(count, [](void* object, std::size_t index) { (*static_cast<Callable*>(object))(index); },
                   const_cast<void*>(static_cast<const void*>(std::addressof(task))));
    }

    /// Splits 0 ... count into ranges of `grain` items (the last may be shorter) and calls body(begin, end) for each.
    /// The ranges depend only on count and grain, never on the number of threads.
    template <class Body>
    void for_ranges(std::size_t count, std::size_t grain, Body&& body) {
        run((count + grain - 1) / grain, [&](std::size_t index) {
            const std::size_t begin = index * grain;
            body(begin, std::min(begin + grain, count));
        });
    }

private:
    using Call = void (*)(void*, std::size_t);

    void run_erased(std::size_t count, Call call, void* object);
    void work_through_batch();
    void end_workers();
    void worker_loop();

    std::vector<std::thread> workers_;
    int spin_rounds_ = 0;

    std::mutex entry_;  // held for the length of one batch, so that batches never mix

    std::mutex mutex_;  // guards everything below, except that `next_` may be moved on by all who are in the batch
    std::condition_variable wake_;
    std::condition_variable finished_;

    // The current batch. A worker joins while it is open. The caller closes it when no task is left and then waits only
    // for the workers inside, so a thread that the system does not let run in time holds up nobody.
    Call call_ = nullptr;
    void* object_ = nullptr;
    std::size_t count_ = 0;
    std::atomic<std::size_t> next_{0};
    bool open_ = false;
    std::exception_ptr error_;
    std::size_t error_index_ = 0;

    // Only changed under the mutex. Atomic, because a thread may look at them for a moment before it goes to sleep.
    std::atomic<std::uint64_t> batch_number_{0};
    std::atomic<unsigned> workers_inside_{0};
    std::atomic<bool> stopping_{false};
};

}  // namespace verlet
