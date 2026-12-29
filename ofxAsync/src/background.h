// Runs functions in the background, on a fixed number of threads.
//
//     background::Pool pool;
//     auto sum = pool.submit([](background::Token token) { return compute(token); }, "sum");
//     sum.onSuccess([this](int value) { shown_ = value; });
//     ...
//     pool.dispatch();  // once per frame, runs the callbacks in this thread
#pragma once

#include "background_engine.h"

#include <limits>

namespace background {

// Refers to a task: copies refer to the same one. Can be used by any thread, also when the pool is gone. Dropping it
// does not cancel the task.
class AnyHandle {
public:
    // Refers to nothing. All functions but this test throw std::logic_error then.
    AnyHandle() = default;
    explicit operator bool() const { return reference_ != nullptr; }

    // Tasks are numbered in the order in which they were submitted, from 1.
    std::uint64_t number() const { return reference()->task->number; }
    const std::string& name() const { return reference()->task->name; }

    State state() const {
        const auto kept = reference();
        return kept->engine->stateOf(*kept->task);
    }
    // The function has returned, or will never run, and is destroyed with everything it has captured.
    bool isFinished() const { return isFinal(state()); }

    // Wait until the task is finished. Callbacks are not needed for this and not run. If the task belongs to the same
    // pool as the one that calls this and is not finished, this throws WaitInsideTask.
    void wait() const { waitUntil(std::nullopt); }
    // The same, but not longer than this time. Says whether the task is finished.
    template <typename Rep, typename Period>
    bool waitFor(std::chrono::duration<Rep, Period> time) const {
        return waitUntil(detail::endOf(time));
    }

    // Asks the task to stop and returns at once. True if this was in time: then the task will not end as `succeeded`. If
    // it was still waiting, it is finished now and never runs. Only if two threads cancel it in the same moment, one of
    // them can return a little before the other one has finished it.
    bool cancel() const {
        const auto kept = reference();
        return kept->engine->cancel(*kept->task);
    }
    // Inside a task of the same pool this throws before it asks.
    void cancelAndWait() const {
        const auto kept = reference();
        kept->engine->cancelAndWait(*kept->task);
    }

    // Whether the calling code is part of this task.
    bool isCurrentTask() const { return detail::InsideTask::of(*reference()->task); }

protected:
    using ReferencePointer = std::shared_ptr<const detail::Reference>;
    explicit AnyHandle(ReferencePointer reference) : reference_(std::move(reference)) {}

    // A copy, because the end of the task destroys what the function has captured, and this handle can be part of it.
    ReferencePointer reference() const {
        if (!reference_) throw std::logic_error("this handle does not belong to a task");
        return reference_;
    }

private:
    bool waitUntil(const detail::End& end) const {
        const auto kept = reference();
        return kept->engine->wait(*kept->task, end);
    }

    ReferencePointer reference_;

    friend class Pool;
};

// T is what the function returns.
//
// The result can be requested once, either by get() or by a callback for success; the second request throws
// AlreadyRequested. A value that nobody requests is destroyed together with the last handle, or before the task is
// finished if there is none any more.
//
// The callbacks run in Pool::dispatch(). Exactly one of the three kinds does, and all are destroyed there. They can be
// added at any time, also after the end of the task.
template <typename T>
class Handle : public AnyHandle {
public:
    Handle() = default;

    // Waits and returns the value. Throws the exception of the task if it has failed, and Cancelled if it was cancelled.
    T get() const {
        const auto kept = reference();
        detail::Task& task = *kept->task;
        const State state = kept->engine->claim(task);
        if (state == State::failed) std::rethrow_exception(task.error);
        if (state == State::cancelled) throw Cancelled(task.describe());
        if constexpr (!std::is_void_v<T>) return takeValue(task);
    }

    // The function gets the value.
    template <typename F>
    Handle onSuccess(F&& function) const {
        if constexpr (std::is_void_v<T>) {
            static_assert(std::is_invocable_v<std::decay_t<F>>, "the task has no value for this callback");
            add(detail::Outcome::success, std::forward<F>(function), [](auto&& f, detail::Task&) { std::invoke(f); });
        } else {
            static_assert(std::is_invocable_v<std::decay_t<F>, T> || std::is_invocable_v<std::decay_t<F>, T&>,
                          "a callback for success takes the value of the task");
            add(detail::Outcome::success, std::forward<F>(function), [](auto&& f, detail::Task& task) {
                T value = takeValue(task);
                if constexpr (std::is_invocable_v<std::decay_t<F>, T>) std::invoke(f, std::move(value));
                else std::invoke(f, value);
            });
        }
        return *this;
    }

    // The function gets the exception as std::exception_ptr. See also messageOf().
    template <typename F>
    Handle onFailure(F&& function) const {
        static_assert(std::is_invocable_v<std::decay_t<F>, std::exception_ptr>,
                      "a callback for failure takes a std::exception_ptr");
        add(detail::Outcome::failure, std::forward<F>(function),
            [](auto&& f, detail::Task& task) { std::invoke(f, task.error); });
        return *this;
    }

    // The function gets nothing.
    template <typename F>
    Handle onCancel(F&& function) const {
        static_assert(std::is_invocable_v<std::decay_t<F>>, "a callback for cancellation takes nothing");
        add(detail::Outcome::cancellation, std::forward<F>(function),
            [](auto&& f, detail::Task&) { std::invoke(f); });
        return *this;
    }

private:
    using AnyHandle::AnyHandle;
    friend class Pool;

    template <typename F, typename Runner>
    class CallbackOf final : public detail::Callback {
    public:
        template <typename Source>
        CallbackOf(Source&& function, Runner runner) : function_(std::forward<Source>(function)), runner_(runner) {}
        void run(detail::Task& task) override { runner_(function_, task); }

    private:
        F function_;
        Runner runner_;
    };

    template <typename F, typename Runner>
    void add(detail::Outcome outcome, F&& function, Runner runner) const {
        const auto kept = reference();
        detail::refuseEmpty(function, "the callback");
        kept->engine->addCallback(kept->task, outcome, std::make_unique<CallbackOf<std::decay_t<F>, Runner>>(
                                                           std::forward<F>(function), runner));
    }

    static T takeValue(detail::Task& task) { return static_cast<detail::ValueTask<T>&>(task).takeValue(); }
};

struct Settings {
    static constexpr std::size_t noLimit = std::numeric_limits<std::size_t>::max();

    // One processor is left for the thread that draws.
    static int defaultWorkers() {
        const unsigned threads = std::thread::hardware_concurrency();
        return threads > 1 ? static_cast<int>(threads - 1) : 1;
    }

    int workers = defaultWorkers();
    // How many submitted tasks can wait while all workers are busy.
    std::size_t maxWaiting = noLimit;
};

class Pool {
public:
    // No thread is started before it is needed.
    explicit Pool(const Settings& settings = {})
        : engine_(std::make_shared<detail::Engine>(checked(settings.workers), settings.maxWaiting)) {}
    explicit Pool(int workers) : Pool(Settings{workers, Settings::noLimit}) {}

    // Asks all tasks to stop, waits until they have returned, and destroys the callbacks that have not run. To do this in
    // one of the tasks of this pool ends the program, because a worker cannot wait for itself.
    ~Pool() {
        if (engine_->isInsideTask()) detail::fatal("a pool was destroyed by one of its own tasks");
        close();
    }
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

    int workers() const { return static_cast<int>(engine_->workerCount()); }

    // The function takes nothing or a Token, and is called once by a worker. Returns at once. Tasks start in the order in
    // which they were submitted. The name is for messages. Can be used by any thread, also inside tasks.
    // Throws std::invalid_argument for an empty function object, QueueFull, or PoolClosed.
    template <typename F>
    Handle<detail::ResultOf<F>> submit(F&& function, std::string name = {}) {
        using Result = detail::ResultOf<F>;
        detail::refuseEmpty(function, "the task");
        auto task = std::make_shared<detail::FunctionTask<Result, std::decay_t<F>>>(std::forward<F>(function),
                                                                                    std::move(name));
        auto reference = std::make_shared<const detail::Reference>(engine_, std::move(task));
        engine_->submit(reference->task);
        return Handle<Result>(std::move(reference));
    }

    // The unfinished task with this number, or an empty handle.
    AnyHandle find(std::uint64_t number) const {
        auto task = engine_->find(number);
        return task ? AnyHandle(std::make_shared<const detail::Reference>(engine_, std::move(task))) : AnyHandle();
    }
    // The names of the tasks that are running at the moment.
    std::vector<std::string> runningTasks() const { return engine_->runningTasks(); }

    // Runs the callbacks of finished tasks, in the order in which the tasks finished, and returns their number. Meant to
    // be called regularly by the main thread: the first thread that calls it remains the only one that can.
    //
    // What becomes ready in the meantime waits for the next call. An exception of a callback comes out of this function;
    // the remaining callbacks wait for the next call.
    //
    // If a task has failed, and nobody has requested its result by get() or added a callback for failure, its exception
    // goes to the error handler. This counts like a callback.
    std::size_t dispatch() { return run(std::numeric_limits<std::size_t>::max(), std::nullopt); }
    // The same with a limit: a number of callbacks, or a time after which no other one is started. At least one runs.
    std::size_t dispatch(std::size_t most) { return run(most, std::nullopt); }
    template <typename Rep, typename Period>
    std::size_t dispatch(std::chrono::duration<Rep, Period> time) {
        return run(std::numeric_limits<std::size_t>::max(), detail::endOf(time));
    }

    // Gets the name of the task and the exception. The default handler, which an empty function restores, prints a line to
    // standard error.
    void setErrorHandler(ErrorHandler handler) { engine_->setErrorHandler(std::move(handler)); }

    // Ask all tasks to stop, and return how many were not finished.
    std::size_t cancelAll() { return engine_->cancelAll().count; }
    // Tasks that are submitted in the meantime are not asked, and not waited for.
    void cancelAllAndWait() { engine_->cancelAllAndWait(); }

    // Wait for all tasks that were submitted before this call.
    void waitForAll() { engine_->waitForAll(std::nullopt); }
    template <typename Rep, typename Period>
    bool waitForAllFor(std::chrono::duration<Rep, Period> time) {
        return engine_->waitForAll(detail::endOf(time));
    }

    // Takes no new tasks from now on, waits until all tasks are finished, and ends the threads. A task that does not
    // look at its token delays this until it returns. Callbacks can still be dispatched. Can be called again.
    void shutdown(Shutdown mode = Shutdown::cancel) { engine_->shutdown(mode, std::nullopt); }
    // The same with a limit for the time. If it returns false, tasks are still running and it has to be called again.
    template <typename Rep, typename Period>
    bool shutdownFor(Shutdown mode, std::chrono::duration<Rep, Period> time) {
        return engine_->shutdown(mode, detail::endOf(time));
    }

    // What the destructor does: like shutdown(), and destroys the callbacks that have not run.
    void close() {
        engine_->shutdown(Shutdown::cancel, std::nullopt);
        engine_->discardCallbacks();
    }

    // Whether the calling code is part of a task of this pool.
    bool isInsideTask() const { return engine_->isInsideTask(); }

private:
    static std::size_t checked(int workers) {
        if (workers < 1) throw std::invalid_argument("a pool needs at least one worker, not " + std::to_string(workers));
        return static_cast<std::size_t>(workers);
    }

    std::size_t run(std::size_t most, const detail::End& end) {
        const auto engine = engine_;  // a callback may destroy the pool
        return engine->dispatch(most, end);
    }

    std::shared_ptr<detail::Engine> engine_;
};

// Ties a task to the life of an object: at the end it is asked to stop, and the destructor waits until it has returned. A
// value that nobody has requested by another handle is destroyed then, too.
// For tasks that use members of the object, this belongs behind these members in the class, because members are destroyed
// from the last to the first.
class ScopedTask {
public:
    ScopedTask() = default;
    ScopedTask(AnyHandle handle) : handle_(std::move(handle)) {}
    ~ScopedTask() { end(); }
    ScopedTask(ScopedTask&& other) noexcept : handle_(std::exchange(other.handle_, AnyHandle())) {}
    // Ends the previous task first.
    ScopedTask& operator=(ScopedTask&& other) noexcept {
        if (this != &other) {
            end();
            handle_ = std::exchange(other.handle_, AnyHandle());
        }
        return *this;
    }

    const AnyHandle& handle() const { return handle_; }

private:
    void end() noexcept {
        if (!handle_) return;
        try {
            handle_.cancelAndWait();
        } catch (const WaitInsideTask&) {
            detail::fatal("a ScopedTask was destroyed by a task of the same pool, which cannot wait for it");
        }
        handle_ = AnyHandle();
    }

    AnyHandle handle_;
};

}  // namespace background
