#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "crew/count.hpp"
#include "crew/detail/callable.hpp"
#include "crew/detail/job.hpp"
#include "crew/detail/team.hpp"
#include "crew/errors.hpp"
#include "crew/outcome.hpp"

namespace crew {

struct Options {
    /// Number of threads, at most Pool::most_threads. `automatic`: one per hardware thread.
    Count threads = automatic;

    /// Jobs that may wait in the queue; running jobs do not count.
    Count capacity = unlimited;

    /// Receives the exceptions of jobs without a future, on the thread of the job and possibly on several threads at
    /// once. Without a handler, or if the handler throws, the exception is kept for Pool::take_exception().
    std::function<void(std::exception_ptr)> on_exception = {};

    /// Called at the beginning of every thread with its number, 0 to threads - 1, for example to name it. If it
    /// throws, the construction of the pool fails with that exception.
    std::function<void(std::size_t)> on_thread_start = {};

    /// Starts a thread that calls the given function once, and returns it. Empty: std::thread. Useful to set what a
    /// thread inherits from its creator, such as the signal mask.
    std::function<std::thread(std::function<void()>)> start_thread = {};
};

/// A fixed number of threads that run jobs from one queue. The constructor starts them, and the destructor finishes
/// all queued jobs and ends them.
///
/// All members may be called from any number of threads, also from jobs, unless noted otherwise. User code never runs
/// while the pool holds its lock.
class Pool {
public:
    static constexpr std::size_t most_threads = 4096;

    explicit Pool(Count threads = automatic) : Pool(with_threads(threads)) {}

    /// Throws std::invalid_argument for more than most_threads threads. Throws what the system reports if it refuses
    /// a thread; the threads that were already running are ended first.
    explicit Pool(Options options)
        : thread_count_(options.threads.value_or(std::max(std::thread::hardware_concurrency(), 1u))),
          capacity_(options.capacity), on_exception_(std::move(options.on_exception)),
          on_thread_start_(std::move(options.on_thread_start)) {
        if (thread_count_ > most_threads)
            throw std::invalid_argument("a pool has at most " + std::to_string(most_threads) + " threads, not " +
                                        std::to_string(thread_count_));
        try {
            start(options.start_thread);
        } catch (...) {
            finish();
            throw;
        }
    }

    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

    /// The same as finish(). Must not run on a thread of the pool itself.
    ~Pool() {
        finish();
        // Threads that were blocked in a member function have been woken by now. They still have to find their way out.
        std::unique_lock lock(mutex_);
        news_.wait(lock, [this] { return guests_ == 0; });
    }

    // Submission. The callable and its arguments are stored by value, as std::thread does; use std::ref to pass a
    // reference. Empty callables throw EmptyJob, and a pool that is shutting down throws PoolClosed. After an
    // exception the job was not taken.
    //
    // On a pool with a capacity, submit() and post() wait for room in the queue. A job of the pool that submits to its
    // own pool never waits and may exceed the capacity: if all workers waited for each other, nothing would go on.

    /// Runs callable(args...) on a worker. The future receives the result or the exception.
    template <class Callable, class... Args>
    [[nodiscard]] auto submit(Callable&& callable, Args&&... args) {
        auto job = make<detail::PromisedJob>(std::forward<Callable>(callable), std::forward<Args>(args)...);
        auto future = job->future();
        push_when_possible(std::move(job));
        return future;
    }

    /// The same without a future and therefore cheaper. Exceptions go to Options::on_exception.
    template <class Callable, class... Args>
    void post(Callable&& callable, Args&&... args) {
        push_when_possible(make<detail::DetachedJob>(std::forward<Callable>(callable), std::forward<Args>(args)...));
    }

    // Variants that respect the capacity in every case and do not wait, or not for longer than `limit`. If the job was
    // not taken, the callable and the arguments are untouched.

    /// The future, or nothing if there was no room.
    template <class Callable, class... Args>
    [[nodiscard]] auto try_submit(Callable&& callable, Args&&... args) {
        return submit_for(std::chrono::seconds(0), std::forward<Callable>(callable), std::forward<Args>(args)...);
    }

    template <class Rep, class Period, class Callable, class... Args>
    [[nodiscard]] auto submit_for(std::chrono::duration<Rep, Period> limit, Callable&& callable, Args&&... args) {
        detail::refuse_empty(callable);
        std::optional<decltype(submit(std::forward<Callable>(callable), std::forward<Args>(args)...))> future;
        if (Reservation place(*this, limit); place) {
            auto job = make<detail::PromisedJob>(std::forward<Callable>(callable), std::forward<Args>(args)...);
            future = job->future();
            place.fill(std::move(job));
        }
        return future;
    }

    /// Whether the job was taken.
    template <class Callable, class... Args>
    [[nodiscard]] bool try_post(Callable&& callable, Args&&... args) {
        return post_for(std::chrono::seconds(0), std::forward<Callable>(callable), std::forward<Args>(args)...);
    }

    template <class Rep, class Period, class Callable, class... Args>
    [[nodiscard]] bool post_for(std::chrono::duration<Rep, Period> limit, Callable&& callable, Args&&... args) {
        detail::refuse_empty(callable);
        Reservation place(*this, limit);
        if (!place) return false;
        place.fill(make<detail::DetachedJob>(std::forward<Callable>(callable), std::forward<Args>(args)...));
        return true;
    }

    /// Runs body(i) for every i with first <= i < last and returns when all calls have ended. The calling thread takes
    /// part, so this works from inside a job, nested, and on a busy pool. The calls run at the same time on several
    /// threads, all on the one `body` that was passed in. A thread takes `block_size` neighbouring indices at a time.
    ///
    /// If a call throws, blocks that have not started are skipped, and the first exception is thrown here once the
    /// running blocks have ended.
    template <class First, class Last, class Body>
    void parallel_for(First first, Last last, Body&& body, Count block_size = automatic) {
        using Index = std::common_type_t<First, Last>;
        parallel_blocks(
            first, last,
            [&body](Index begin, Index end) {
                for (Index i = begin; i != end; ++i) std::invoke(body, Index(i));
            },
            block_size);
    }

    /// The same with body(begin, end) for whole blocks, which cover the range without gap or overlap.
    template <class First, class Last, class Body>
    void parallel_blocks(First first, Last last, Body&& body, Count block_size = automatic) {
        static_assert(detail::is_index<First> && detail::is_index<Last>, "a range consists of two integers");
        using Index = std::common_type_t<First, Last>;
        const auto begin = detail::index_from<Index>(first);
        const std::uint64_t length = detail::distance(begin, detail::index_from<Index>(last));
        if (length == 0) return;
        // Several blocks per thread even out blocks that take different times.
        const std::uint64_t suitable = std::max<std::uint64_t>(length / (std::uint64_t{8} * (thread_count_ + 1)), 1);
        const std::uint64_t size = block_size.given() ? block_size.value_or(1) : suitable;
        detail::Loop<Index, std::remove_reference_t<Body>> loop(begin, length, size, body);
        run_team(loop);
    }

    /// Waits for a future and returns its result. In a job of this pool, other queued jobs run in the meantime, on top
    /// of the waiting one; a future.get() instead can block for ever, if every worker waits for a job that is still in
    /// the queue. Takes std::future and std::shared_future of any origin.
    template <class Future>
    decltype(auto) await(Future&& future) {
        if (!future.valid()) throw std::future_error(std::future_errc::no_state);
        if (inside())
            help_until([&future] {
                return future.wait_for(std::chrono::seconds(0)) != std::future_status::timeout;
            });
        return future.get();
    }

    /// Waits until no job is queued or running, including jobs that were submitted by jobs. The effects of all of them
    /// are visible then, and their callables are destroyed. Throws WaitsForItself in a job of this pool.
    void wait_idle() {
        refuse_inside("wait_idle");
        std::unique_lock lock(mutex_);
        const Guest guest(*this);
        news_.wait(lock, [this] { return idle(); });
    }

    /// The same with a time limit. Returns whether the pool became idle.
    template <class Rep, class Period>
    [[nodiscard]] bool wait_idle_for(std::chrono::duration<Rep, Period> limit) {
        refuse_inside("wait_idle_for");
        const auto deadline = deadline_after(limit);
        std::unique_lock lock(mutex_);
        const Guest guest(*this);
        return news_.wait_until(lock, deadline, [this] { return idle(); });
    }

    /// Ends the pool after all queued jobs. From now on only jobs of this pool can submit, and what they submit runs,
    /// too. Returns when all threads have ended. May be called repeatedly and by several threads. Throws
    /// WaitsForItself in a job of this pool.
    void finish() {
        refuse_inside("finish");
        std::unique_lock lock(mutex_);
        close(State::finishing);
        end(lock);
    }

    /// Ends the pool after the running jobs, also if another thread is waiting in finish(). Queued jobs are destroyed;
    /// their futures receive JobDiscarded. Returns the number of jobs that this call discarded.
    std::size_t discard() {
        refuse_inside("discard");
        std::size_t count = 0;
        std::unique_lock lock(mutex_);
        close(State::discarding);
        // Nothing can be added any more, so the queue is taken over as it is. The helpers of parallel loops only leave
        // the queue. The callers of these loops do the work alone.
        detail::Queue rest;
        while (detail::Job* job = queue_.front()) {
            unlink(*job);
            if (!job->team) rest.push_back(*job);
        }
        queued_ = 0;
        lock.unlock();
        while (detail::Job* job = rest.front()) {
            rest.remove(*job);
            job->discard();
            delete job;
            ++count;
        }
        lock.lock();
        news_.notify_all(); // a running job may wait for the future of a discarded one
        end(lock);
        return count;
    }

    /// The first exception of a job without a future that no handler took, or null. Forgets it, so that the next one
    /// can be kept. Exceptions that occur while one is kept are lost.
    std::exception_ptr take_exception() noexcept {
        const std::lock_guard lock(mutex_);
        return std::exchange(kept_exception_, nullptr);
    }

    /// The number of threads the pool was made with.
    std::size_t thread_count() const noexcept { return thread_count_; }
    /// Jobs that wait in the queue at this moment.
    std::size_t queued() const {
        const std::lock_guard lock(mutex_);
        return queued_;
    }
    /// Jobs that have begun and not ended. A job that runs others in await() counts as well, and every job still counts
    /// for a moment after its future has become ready.
    std::size_t running() const {
        const std::lock_guard lock(mutex_);
        return running_;
    }
    /// Threads that are blocked in a member function: they wait for room in the queue, for the pool to become idle, for
    /// the end of a loop, or for the end of the pool.
    std::size_t waiting() const {
        const std::lock_guard lock(mutex_);
        return guests_;
    }

private:
    using Clock = std::chrono::steady_clock;
    using Lock = std::unique_lock<std::mutex>;

    enum class State { open, finishing, discarding };

    /// What a thread knows about the pool it belongs to.
    struct Worker {
        const Pool* pool = nullptr;
        detail::OwnJobs jobs; ///< submitted by this thread and still in the queue
    };
    static Worker& this_worker() noexcept {
        static thread_local Worker worker;
        return worker;
    }

    /// A thread that waits inside a member function. The lock is held at both ends of its life.
    class Guest {
    public:
        explicit Guest(Pool& pool) : pool_(pool) { ++pool_.guests_; }
        Guest(const Guest&) = delete;
        Guest& operator=(const Guest&) = delete;
        ~Guest() {
            if (--pool_.guests_ == 0 && pool_.ended_) pool_.news_.notify_all();
        }

    private:
        Pool& pool_;
    };

    /// A place in the queue that is taken before the job exists. The job is only made, and the callable only moved
    /// from, when it is certain that there is room. Making it runs user code, which must not happen under the lock.
    class Reservation {
    public:
        template <class Rep, class Period>
        Reservation(Pool& pool, std::chrono::duration<Rep, Period> limit) : pool_(pool) {
            const auto deadline = deadline_after(limit);
            Lock lock(pool_.mutex_);
            const Guest guest(pool_);
            valid_ = pool_.room_.wait_until(lock, deadline, [this] { return !pool_.accepts() || pool_.has_room(); });
            if (!pool_.accepts()) throw PoolClosed();
            if (valid_) ++pool_.reserved_;
        }
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        ~Reservation() {
            if (!valid_) return;
            const std::lock_guard lock(pool_.mutex_);
            --pool_.reserved_;
            pool_.room_.notify_one();
        }

        explicit operator bool() const noexcept { return valid_; }

        void fill(std::unique_ptr<detail::Job> job) {
            const std::lock_guard lock(pool_.mutex_);
            if (!pool_.accepts()) throw PoolClosed();
            --pool_.reserved_;
            valid_ = false;
            pool_.push(*job.release());
        }

    private:
        Pool& pool_;
        bool valid_ = false;
    };

    static Options with_threads(Count threads) {
        Options options;
        options.threads = threads;
        return options;
    }

    /// Now plus a duration, without overflow for the largest ones. "Not a number" counts as no time.
    template <class Rep, class Period>
    static Clock::time_point deadline_after(std::chrono::duration<Rep, Period> limit) {
        constexpr std::chrono::duration<double> practically_endless(1e9); // some 30 years
        const auto now = Clock::now();
        const std::chrono::duration<double> seconds(limit);
        if (!(seconds.count() > 0)) return now;
        return now + std::chrono::duration_cast<Clock::duration>(std::min(seconds, practically_endless));
    }

    template <template <class> class Kind, class Callable, class... Args>
    static auto make(Callable&& callable, Args&&... args) {
        detail::refuse_empty(callable);
        return std::make_unique<Kind<detail::BoundOf<Callable, Args...>>>(std::forward<Callable>(callable),
                                                                          std::forward<Args>(args)...);
    }

    bool inside() const noexcept { return this_worker().pool == this; }
    void refuse_inside(const char* operation) const {
        if (inside()) throw WaitsForItself(operation);
    }

    // The lock is held from here on, unless noted.

    bool accepts() const noexcept {
        return state_ == State::open || (state_ == State::finishing && inside());
    }
    bool has_room() const noexcept {
        return !capacity_.given() || queued_ + reserved_ < capacity_.value_or(1);
    }
    bool idle() const noexcept { return running_ == 0 && queue_.empty(); }

    /// Without the lock.
    void push_when_possible(std::unique_ptr<detail::Job> job) {
        Lock lock(mutex_);
        if (!inside() && state_ == State::open && !has_room()) {
            const Guest guest(*this);
            room_.wait(lock, [this] { return state_ != State::open || has_room(); });
        }
        if (!accepts()) {
            lock.unlock(); // the job is destroyed on the way out
            throw PoolClosed();
        }
        push(*job.release());
    }

    void push(detail::Job& job) noexcept {
        queue_.push_back(job);
        ++queued_;
        if (inside()) {
            job.owner = &this_worker().jobs;
            job.owner->push_back(job);
        }
        wake_for_work();
    }

    void wake_for_work() noexcept {
        // Under the lock, although the woken thread has to wait for it then: once it is released, the pool may
        // disappear at any moment.
        if (sleeping_ > 0) work_.notify_one();
        if (helping_ > 0) news_.notify_all();
    }

    void unlink(detail::Job& job) noexcept {
        queue_.remove(job);
        if (job.owner) std::exchange(job.owner, nullptr)->remove(job);
    }

    /// Takes a job out of the queue and runs it. Releases the lock meanwhile.
    void run(Lock& lock, detail::Job& job) {
        unlink(job);
        // The helper of a loop belongs to the caller of the loop and may be gone after the last line of this function.
        detail::Team* const team = job.team;
        if (team) {
            ++team->active;
        } else {
            --queued_;
            if (capacity_.given()) room_.notify_one();
        }
        ++running_;
        lock.unlock();

        std::exception_ptr error = job.run();
        if (!team) {
            delete &job;
            if (error) error = hand_over(std::move(error));
        }

        lock.lock();
        if (error) {
            std::exception_ptr& kept = team ? team->error : kept_exception_;
            if (!kept) {
                kept = std::move(error);
            } else {
                // Only the first one is kept. Destroying the other one may run user code.
                lock.unlock();
                error = nullptr;
                lock.lock();
            }
        }
        --running_;
        const bool loop_ended = team && --team->active == 0;
        if (idle() && state_ != State::open) work_.notify_all(); // nothing can follow, the workers can go
        if (loop_ended || helping_ > 0 || idle()) news_.notify_all();
    }

    /// Gives an exception to the handler. Returns what is left to keep. Without the lock.
    std::exception_ptr hand_over(std::exception_ptr error) const noexcept {
        if (!on_exception_) return error;
        try {
            on_exception_(std::move(error));
        } catch (...) {
            return std::current_exception();
        }
        return nullptr;
    }

    /// The life of a thread. Without the lock.
    void work(std::size_t number) {
        if (on_thread_start_) {
            std::exception_ptr error;
            try {
                on_thread_start_(number);
            } catch (...) {
                error = std::current_exception();
            }
            const std::lock_guard lock(mutex_);
            // The constructor is waiting and fetches the exception from here.
            if (!kept_exception_) kept_exception_ = std::exchange(error, nullptr);
            ++begun_;
            news_.notify_all();
        }

        this_worker().pool = this;
        Lock lock(mutex_);
        for (;;) {
            if (detail::Job* job = queue_.front()) {
                run(lock, *job);
            } else if (state_ == State::discarding || (state_ == State::finishing && running_ == 0)) {
                break;
            } else {
                ++sleeping_;
                work_.wait(lock);
                --sleeping_;
            }
        }
        this_worker().pool = nullptr;
    }

    /// Runs queued jobs until `ready`. Without the lock.
    template <class Ready>
    void help_until(Ready ready) {
        // A future does not tell the pool when it becomes ready. The end of a job is always noticed, but the value may
        // come from somewhere else, and then it has to be looked for.
        constexpr std::chrono::milliseconds look_again(1);
        Lock lock(mutex_);
        while (!ready()) {
            // The jobs that this thread submitted come first, the latest before the others. Then the depth of the stack
            // follows the depth of the recursion; in the order of the queue it would follow the number of jobs.
            detail::Job* job = this_worker().jobs.back();
            if (!job) job = queue_.front();
            if (job) {
                run(lock, *job);
            } else {
                ++helping_;
                news_.wait_for(lock, look_again);
                --helping_;
            }
        }
    }

    /// Works on a loop together with the threads that are free. Without the lock.
    void run_team(detail::Team& team) {
        const bool is_worker = inside();
        const std::uint64_t others = thread_count_ - (is_worker ? 1 : 0);
        std::vector<std::unique_ptr<detail::Job>> helpers(static_cast<std::size_t>(std::min(others, team.blocks - 1)));
        for (auto& helper : helpers) helper = std::make_unique<detail::Helper>(team);

        Lock lock(mutex_);
        if (!is_worker && state_ != State::open) throw PoolClosed();
        if (accepts())
            for (const auto& helper : helpers) {
                queue_.push_back(*helper);
                wake_for_work();
            }
        lock.unlock();

        std::exception_ptr error = team.work();

        lock.lock();
        // Every block has been taken by now. Helpers that are still in the queue came too late.
        for (const auto& helper : helpers)
            if (helper->in_queue.linked) queue_.remove(*helper);
        if (idle()) {
            if (state_ != State::open) work_.notify_all();
            news_.notify_all();
        }
        if (error && !team.error) team.error = std::exchange(error, nullptr);
        if (team.active > 0) {
            const Guest guest(*this);
            news_.wait(lock, [&team] { return team.active == 0; });
        }
        lock.unlock();
        if (team.error) std::rethrow_exception(std::exchange(team.error, nullptr));
    }

    /// Called by the constructor, without the lock.
    void start(const std::function<std::thread(std::function<void()>)>& start_thread) {
        threads_.reserve(thread_count_); // so that no thread that has been started can get lost
        for (std::size_t number = 0; number < thread_count_; ++number) {
            const auto body = [this, number] { work(number); };
            std::thread thread = start_thread ? start_thread(body) : std::thread(body);
            if (!thread.joinable()) throw std::invalid_argument("start_thread has to return a running thread");
            threads_.push_back(std::move(thread));
        }
        if (on_thread_start_) {
            Lock lock(mutex_);
            news_.wait(lock, [this] { return begun_ == thread_count_; });
            if (kept_exception_) std::rethrow_exception(std::exchange(kept_exception_, nullptr));
        }
    }

    void close(State state) noexcept {
        if (state_ != State::discarding) state_ = state;
        work_.notify_all();
        room_.notify_all();
    }

    /// Waits for the threads. The first one to come here joins them.
    void end(Lock& lock) {
        const Guest guest(*this);
        if (!ending_) {
            ending_ = true;
            lock.unlock();
            for (std::thread& thread : threads_) thread.join();
            lock.lock();
            ended_ = true;
            news_.notify_all();
        } else {
            news_.wait(lock, [this] { return ended_; });
        }
    }

    const std::size_t thread_count_;
    const Count capacity_;
    const std::function<void(std::exception_ptr)> on_exception_;
    const std::function<void(std::size_t)> on_thread_start_;
    std::vector<std::thread> threads_;

    mutable std::mutex mutex_; // protects everything below
    std::condition_variable work_; ///< for sleeping workers: there is a job, or it is time to go
    std::condition_variable room_; ///< for blocked submissions: the queue got shorter, or the pool was closed
    std::condition_variable news_; ///< for everyone else: a job, a loop or the pool has ended
    detail::Queue queue_;          ///< jobs and helpers of loops
    std::size_t queued_ = 0;       ///< jobs in the queue, without the helpers of loops
    std::size_t reserved_ = 0;     ///< places for jobs that are being made
    std::size_t running_ = 0;
    std::size_t sleeping_ = 0; ///< workers that wait for work_
    std::size_t helping_ = 0;  ///< jobs that wait for a future with nothing to do
    std::size_t guests_ = 0;   ///< threads that wait in a member function, sleeping workers excepted
    std::size_t begun_ = 0; ///< threads whose on_thread_start has ended
    State state_ = State::open;
    bool ending_ = false;
    bool ended_ = false;
    std::exception_ptr kept_exception_;
};

} // namespace crew
