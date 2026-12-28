#include "verlet/task_pool.hpp"

#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace verlet {
namespace {

/// Lives as long as the current thread executes tasks of a pool, to recognise a run() from inside a task. Tasks of one
/// pool may run tasks of another, so there can be several of these objects, one around the other.
class ActivePool {
public:
    explicit ActivePool(const TaskPool* pool) : pool_(pool), around_(innermost_) { innermost_ = this; }
    ~ActivePool() { innermost_ = around_; }
    ActivePool(const ActivePool&) = delete;
    ActivePool& operator=(const ActivePool&) = delete;

    static bool contains(const TaskPool* pool) {
        for (const ActivePool* active = innermost_; active != nullptr; active = active->around_) {
            if (active->pool_ == pool) return true;
        }
        return false;
    }

private:
    static thread_local const ActivePool* innermost_;

    const TaskPool* pool_;
    const ActivePool* around_;
};

thread_local const ActivePool* ActivePool::innermost_ = nullptr;

// A physics step is a sequence of very short batches. Waiting a few microseconds before going to sleep saves most of
// the wake-ups between them. The number of rounds is fixed, so an idle pool always ends up asleep.
template <class Condition>
bool spin_until(int rounds, Condition&& condition) {
    for (int i = 0; i < rounds; ++i) {
        if (condition()) return true;
        std::this_thread::yield();
    }
    return condition();
}

}  // namespace

unsigned TaskPool::hardware_threads() noexcept {
    return std::clamp(std::thread::hardware_concurrency(), 1u, max_threads);
}

TaskPool::TaskPool(unsigned threads) {
    if (threads < 1 || threads > max_threads) {
        throw std::invalid_argument("the number of threads must be between 1 and " + std::to_string(max_threads));
    }
    // More threads than processors: a waiting thread would only keep the others from working.
    spin_rounds_ = threads <= hardware_threads() ? 200 : 0;
    workers_.reserve(threads - 1);
    try {
        for (unsigned i = 1; i < threads; ++i) workers_.emplace_back([this] { worker_loop(); });
    } catch (...) {
        // The system refused another thread. End the ones that exist before reporting it.
        end_workers();
        try {
            throw;
        } catch (const std::system_error& error) {
            throw std::system_error(error.code(), "cannot start " + std::to_string(threads) + " threads");
        }
    }
}

TaskPool::~TaskPool() {
    const std::lock_guard<std::mutex> batch(entry_);  // another thread may still be inside run()
    end_workers();
}

void TaskPool::end_workers() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    for (std::thread& worker : workers_) worker.join();
}

void TaskPool::run_erased(std::size_t count, Call call, void* object) {
    if (count == 0) return;
    const auto run_all_here = [&] {
        const ActivePool active(this);
        for (std::size_t i = 0; i < count; ++i) call(object, i);
    };
    if (ActivePool::contains(this)) return run_all_here();

    const std::lock_guard<std::mutex> batch(entry_);
    if (workers_.empty() || count == 1) return run_all_here();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        call_ = call;
        object_ = object;
        count_ = count;
        next_.store(0, std::memory_order_relaxed);
        open_ = true;
        batch_number_.fetch_add(1, std::memory_order_relaxed);
    }
    wake_.notify_all();

    work_through_batch();

    const auto all_done = [this] { return workers_inside_.load(std::memory_order_relaxed) == 0; };
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        open_ = false;
    }
    spin_until(spin_rounds_, all_done);
    std::unique_lock<std::mutex> lock(mutex_);
    finished_.wait(lock, all_done);
    const std::exception_ptr error = std::exchange(error_, nullptr);
    lock.unlock();
    if (error) std::rethrow_exception(error);
}

void TaskPool::work_through_batch() {
    const ActivePool active(this);
    for (;;) {
        const std::size_t index = next_.fetch_add(1, std::memory_order_relaxed);
        if (index >= count_) return;
        try {
            call_(object_, index);
        } catch (...) {
            next_.store(count_, std::memory_order_relaxed);
            const std::lock_guard<std::mutex> lock(mutex_);
            if (!error_ || index < error_index_) {
                error_ = std::current_exception();
                error_index_ = index;
            }
        }
    }
}

void TaskPool::worker_loop() {
    std::uint64_t seen = 0;
    const auto news = [&] {
        return stopping_.load(std::memory_order_relaxed) || batch_number_.load(std::memory_order_relaxed) != seen;
    };
    for (;;) {
        spin_until(spin_rounds_, news);
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock, news);
        if (stopping_) return;
        seen = batch_number_;
        if (!open_) continue;  // the others have done everything already
        ++workers_inside_;
        lock.unlock();
        work_through_batch();
        lock.lock();
        if (--workers_inside_ == 0) finished_.notify_one();
    }
}

}  // namespace verlet
