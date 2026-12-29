// Workers, queue and callbacks. For internal use: Pool and Handle are the public side of it.
//
// One mutex protects the state of the pool and of all its tasks. No code of the user runs while it is locked: no task, no
// callback, and also no destructor of what they have captured.
#pragma once

#include "background_task.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <system_error>
#include <thread>
#include <vector>

namespace background {

enum class Shutdown {
    cancel,  // ask running tasks to stop, drop the waiting ones
    finish,  // run all waiting tasks first
};

using ErrorHandler = std::function<void(const std::string& task, std::exception_ptr error)>;

namespace detail {

using End = std::optional<Clock::time_point>;

[[noreturn]] inline void fatal(const char* message) {
    std::fprintf(stderr, "background: %s\n", message);
    std::terminate();
}

inline void printError(const std::string& task, const std::exception_ptr& error) {
    std::string line = "background: " + task + " failed: " + messageOf(error);
    std::replace_if(line.begin(), line.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');
    std::fprintf(stderr, "%s\n", line.c_str());
}

class Engine;

// Marks the time in which a thread executes code of a task, which includes the destructors of what it has captured.
class InsideTask {
public:
    InsideTask(const Engine& engine, const Task& task) : engine_(engine), task_(task), previous_(innermost()) {
        innermost() = this;
    }
    ~InsideTask() { innermost() = previous_; }
    InsideTask(const InsideTask&) = delete;
    InsideTask& operator=(const InsideTask&) = delete;

    static bool of(const Engine& engine) {
        return any([&](const InsideTask& inside) { return &inside.engine_ == &engine; });
    }
    static bool of(const Task& task) {
        return any([&](const InsideTask& inside) { return &inside.task_ == &task; });
    }

private:
    template <typename Condition>
    static bool any(Condition condition) {
        for (const InsideTask* inside = innermost(); inside; inside = inside->previous_)
            if (condition(*inside)) return true;
        return false;
    }
    static const InsideTask*& innermost() {
        thread_local const InsideTask* innermost = nullptr;
        return innermost;
    }

    const Engine& engine_;
    const Task& task_;
    const InsideTask* const previous_;
};

class Engine {
public:
    using TaskPointer = std::shared_ptr<Task>;
    using Lock = std::unique_lock<std::mutex>;

    Engine(std::size_t workers, std::size_t maxWaiting) : workerCount_(workers), maxWaiting_(maxWaiting) {}
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    std::size_t workerCount() const { return workerCount_; }

    void submit(const TaskPointer& task) {
        const Lock lock(mutex_);
        if (closed_) throw PoolClosed("the pool is shutting down and takes no new tasks");
        // A task for which a worker is free is not a waiting one, even if that worker has not woken up yet.
        const std::size_t free = idle_ + (workerCount_ - threads_.size());
        if (waiting_.size() >= free && waiting_.size() - free >= maxWaiting_)
            throw QueueFull("the limit of " + std::to_string(maxWaiting_) + " waiting tasks is reached");
        task->number = lastNumber_ + 1;
        unfinished_.emplace(task->number, task);
        try {
            waiting_.emplace(task->number, task);
            if (waiting_.size() > idle_ && threads_.size() < workerCount_) startWorker();
        } catch (...) {
            waiting_.erase(task->number);
            unfinished_.erase(task->number);
            throw;
        }
        ++lastNumber_;
        workToDo_.notify_one();
    }

    State stateOf(const Task& task) const {
        const Lock lock(mutex_);
        return task.state;
    }

    // Every handle is announced, but not every copy. So it is known when nobody can ask for the value any more.
    void addReference(Task& task) {
        const Lock lock(mutex_);
        ++task.references;
    }
    void removeReference(Task& task) {
        {
            const Lock lock(mutex_);
            --task.references;
            if (!isFinal(task.state) || !task.isValueUnwanted()) return;  // otherwise the worker or a dispatch does it
        }
        task.dropValue();
    }

    // Nothing if there is no unfinished task with this number.
    TaskPointer find(std::uint64_t number) const {
        const Lock lock(mutex_);
        const auto place = unfinished_.find(number);
        return place == unfinished_.end() ? nullptr : place->second;
    }

    std::vector<std::string> runningTasks() const {
        const Lock lock(mutex_);
        std::vector<std::string> names;
        for (const auto& [number, task] : unfinished_)
            if (task->state == State::running) names.push_back(task->describe());
        return names;
    }

    bool cancel(Task& task) {
        {
            const Lock lock(mutex_);
            if (isFinal(task.state)) return false;
            task.signal->set();
            if (waiting_.erase(task.number) == 0) return true;
        }
        finishUnstarted(task);
        return true;
    }

    struct Request {
        std::size_t count = 0;   // tasks that were asked to stop
        std::uint64_t last = 0;  // the last task that was submitted before
    };

    // Can close the pool in the same moment. So a task that is refused for this reason has been asked to stop, too.
    Request cancelAll(bool andClose = false) {
        std::map<std::uint64_t, TaskPointer> dropped;
        Request request;
        {
            const Lock lock(mutex_);
            if (andClose) close();
            request = {unfinished_.size(), lastNumber_};
            for (const auto& [number, task] : unfinished_) task->signal->set();
            dropped.swap(waiting_);
        }
        for (const auto& [number, task] : dropped) finishUnstarted(*task);
        return request;
    }

    bool wait(const Task& task, const End& end) {
        Lock lock(mutex_);
        return wait(lock, task, end);
    }

    void cancelAndWait(Task& task) {
        {
            const Lock lock(mutex_);
            if (!isFinal(task.state)) refuseInsideTask(task);
        }
        cancel(task);
        wait(task, std::nullopt);
    }

    bool waitForAll(const End& end) {
        Lock lock(mutex_);
        refuseInsideTask();
        return waitForAllUpTo(lastNumber_, lock, end);
    }

    // Tasks that come after the request are not asked to stop, so this must not wait for them.
    void cancelAllAndWait() {
        refuseInsideTask();
        const std::uint64_t last = cancelAll().last;
        Lock lock(mutex_);
        waitForAllUpTo(last, lock, std::nullopt);
    }

    // Waits until a task is final and reserves its result for the caller.
    State claim(Task& task) {
        Lock lock(mutex_);
        if (task.claimed || task.isGiven(Outcome::success)) refuseSecondRequest(task);
        if (!isFinal(task.state)) refuseInsideTask(task);
        task.claimed = true;
        wait(lock, task, std::nullopt);
        // Nobody else has to be told about the error now.
        if (!task.needsDispatch())
            for (auto* list : {&ready_, &due_}) list->erase(task.finishNumber);
        return task.state;
    }

    void addCallback(const TaskPointer& task, Outcome outcome, std::unique_ptr<Callback> callback) {
        const Lock lock(mutex_);
        if (gone_) throw PoolClosed("the pool is gone, the callback would never run");
        if (task->isGiven(outcome) || (outcome == Outcome::success && task->claimed)) refuseSecondRequest(*task);
        if (isFinal(task->state)) {
            // What is added during a dispatch has to wait for the next one, together with what was already there.
            if (dispatching_) ready_.insert(due_.extract(task->finishNumber));
            if (due_.count(task->finishNumber) == 0) ready_.emplace(task->finishNumber, task);
        }
        task->callbacks[static_cast<std::size_t>(outcome)] = std::move(callback);
        task->given[static_cast<std::size_t>(outcome)] = true;
    }

    void setErrorHandler(ErrorHandler handler) {
        auto next = std::make_shared<const ErrorHandler>(handler ? std::move(handler) : ErrorHandler(printError));
        const Lock lock(mutex_);
        next.swap(errorHandler_);
    }

    std::size_t dispatch(std::size_t most, const End& end) {
        Lock lock(mutex_);
        if (InsideTask::of(*this)) throw WrongDispatch("a task cannot run the callbacks, they belong to another thread");
        if (dispatcher_ == std::thread::id()) dispatcher_ = std::this_thread::get_id();
        if (dispatcher_ != std::this_thread::get_id())
            throw WrongDispatch("only the thread that has called dispatch() first can do it");
        if (dispatching_) throw WrongDispatch("a callback cannot call dispatch()");
        struct Dispatching {
            Dispatching(Engine& e, Lock& l) : engine(e), lock(l) { engine.dispatching_ = true; }
            ~Dispatching() {
                if (!lock.owns_lock()) lock.lock();
                engine.dispatching_ = false;
            }
            Engine& engine;
            Lock& lock;
        } dispatching(*this, lock);

        due_.merge(ready_);
        std::size_t count = 0;
        while (count == 0 || (count < most && !(end && Clock::now() >= *end))) {
            if (!lock.owns_lock()) lock.lock();
            if (due_.empty()) break;
            const TaskPointer task = std::move(due_.begin()->second);
            due_.erase(due_.begin());
            Callbacks callbacks = std::move(task->callbacks);
            const auto handler = task->needsDispatch() ? errorHandler_ : nullptr;
            // All that was taken out is destroyed at the end of this round, when the mutex is free.
            lock.unlock();
            const auto& callback = callbacks[static_cast<std::size_t>(outcomeOf(task->state))];
            if (callback) callback->run(*task);
            else if (handler) (*handler)(task->describe(), task->error);
            if (callback || handler) ++count;
        }
        return count;
    }

    // False if there are still tasks at the end of the time.
    bool shutdown(Shutdown mode, const End& end) {
        refuseInsideTask();
        if (mode == Shutdown::cancel) cancelAll(true);
        Lock lock(mutex_);
        if (mode == Shutdown::finish) close();
        if (!waitUntil(changed_, lock, end, [this] { return unfinished_.empty(); })) return false;
        // The workers have nothing to do any more and end by themselves. If several threads shut down the pool at the
        // same time, one of them joins the workers and the others wait for it.
        changed_.wait(lock, [this] { return !joining_; });
        std::vector<std::thread> threads;
        threads.swap(threads_);
        joining_ = true;
        lock.unlock();
        for (std::thread& thread : threads) thread.join();
        lock.lock();
        joining_ = false;
        changed_.notify_all();
        return true;
    }

    // Destroys all callbacks that have not run. After this there is no dispatch any more. Needs a complete shutdown.
    void discardCallbacks() {
        std::vector<Callbacks> discarded;
        std::map<std::uint64_t, TaskPointer> ready, due;
        std::shared_ptr<const ErrorHandler> handler;
        const Lock lock(mutex_);
        gone_ = true;
        ready.swap(ready_);
        due.swap(due_);
        handler.swap(errorHandler_);
        // Handles can keep the tasks alive, but not their callbacks.
        for (const auto* list : {&ready, &due})
            for (const auto& [number, task] : *list) discarded.push_back(std::move(task->callbacks));
    }

    bool isInsideTask() const { return InsideTask::of(*this); }

private:
    // Needs the mutex.
    void close() {
        closed_ = true;
        workToDo_.notify_all();
    }

    bool waitForAllUpTo(std::uint64_t last, Lock& lock, const End& end) {
        return waitUntil(changed_, lock, end,
                         [&] { return unfinished_.empty() || unfinished_.begin()->first > last; });
    }

    bool wait(Lock& lock, const Task& task, const End& end) {
        if (isFinal(task.state)) return true;
        refuseInsideTask(task);
        return waitUntil(changed_, lock, end, [&] { return isFinal(task.state); });
    }

    void refuseInsideTask(const Task& other) const {
        if (!InsideTask::of(*this)) return;
        const std::string whom = InsideTask::of(other) ? "itself" : other.describe() + " of the same pool";
        throw WaitInsideTask("a task cannot wait for " + whom + ": it occupies a worker, and if all workers waited, nobody "
                             "would do the work");
    }
    void refuseInsideTask() const {
        if (InsideTask::of(*this))
            throw WaitInsideTask("a task cannot wait for all tasks of its own pool, nor shut it down: it is one of them");
    }
    [[noreturn]] static void refuseSecondRequest(const Task& task) {
        throw AlreadyRequested("the result of " + task.describe() + " was already requested, by get() or by a callback");
    }

    void startWorker() {
        try {
            threads_.emplace_back([this] { work(); });
        } catch (const std::system_error&) {
            // With fewer workers than planned everything still gets done, but not without any.
            if (threads_.empty()) throw;
            return;
        }
        ++idle_;
    }

    void work() {
        Lock lock(mutex_);
        for (;;) {
            workToDo_.wait(lock, [this] { return !waiting_.empty() || closed_; });
            if (waiting_.empty()) return;
            Task& task = *waiting_.begin()->second;
            waiting_.erase(waiting_.begin());
            --idle_;
            task.state = State::running;
            lock.unlock();
            State result = execute(task);
            lock.lock();
            if (result == State::succeeded && (task.signal->isSet() || task.isValueUnwanted())) {
                lock.unlock();
                {
                    const InsideTask inside(*this, task);
                    task.dropValue();
                }
                lock.lock();
                if (task.signal->isSet()) result = State::cancelled;
            }
            finish(task, result);
            ++idle_;
        }
    }

    State execute(Task& task) {
        const InsideTask inside(*this, task);
        State result = State::succeeded;
        try {
            task.callFunction();
        } catch (const Cancelled&) {
            result = State::cancelled;
        } catch (...) {
            result = State::failed;
            task.error = std::current_exception();
        }
        task.dropFunction();
        return result;
    }

    // For a task that was taken out of the queue by a cancel request.
    void finishUnstarted(Task& task) {
        {
            const InsideTask inside(*this, task);
            task.dropFunction();
        }
        const Lock lock(mutex_);
        finish(task, State::cancelled);
    }

    // Needs the mutex. Until now `unfinished_` has kept the task alive. If nobody else does, it is destroyed here, but then
    // it has nothing of the user any more: neither the function, nor a value that nobody wants, nor callbacks. An exception
    // is kept by the next dispatch or by a caller of get(), so that workers do not destroy it.
    void finish(Task& task, State state) {
        task.state = state;
        task.finishNumber = ++lastFinishNumber_;
        auto place = unfinished_.extract(task.number);
        if (task.needsDispatch()) {
            place.key() = task.finishNumber;
            ready_.insert(std::move(place));
        }
        changed_.notify_all();
    }

    const std::size_t workerCount_;
    const std::size_t maxWaiting_;

    mutable std::mutex mutex_;
    std::condition_variable workToDo_;  // for the workers
    std::condition_variable changed_;   // for everybody who waits for tasks
    std::vector<std::thread> threads_;
    std::size_t idle_ = 0;  // workers without a task
    bool closed_ = false;   // takes no new tasks
    bool joining_ = false;
    bool gone_ = false;  // runs no callbacks

    // By number. A task in `waiting_` is also in `unfinished_`.
    std::map<std::uint64_t, TaskPointer> unfinished_, waiting_;
    std::uint64_t lastNumber_ = 0;

    // Tasks for the thread that dispatches, in the order in which they ended: `ready_` for the next dispatch, `due_` for
    // the present one, or left over by a limit or an exception.
    std::map<std::uint64_t, TaskPointer> ready_, due_;
    std::uint64_t lastFinishNumber_ = 0;
    std::shared_ptr<const ErrorHandler> errorHandler_ = std::make_shared<const ErrorHandler>(printError);
    std::thread::id dispatcher_;
    bool dispatching_ = false;
};

// What all copies of a handle share.
class Reference {
public:
    Reference(std::shared_ptr<Engine> itsEngine, std::shared_ptr<Task> itsTask)
        : engine(std::move(itsEngine)), task(std::move(itsTask)) {
        engine->addReference(*task);
    }
    ~Reference() { engine->removeReference(*task); }
    Reference(const Reference&) = delete;
    Reference& operator=(const Reference&) = delete;

    const std::shared_ptr<Engine> engine;
    const std::shared_ptr<Task> task;
};

}  // namespace detail

}  // namespace background
