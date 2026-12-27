#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <future>
#include <optional>
#include <utility>

#include "crew/detail/callable.hpp"
#include "crew/errors.hpp"

namespace crew::detail {

template <class T>
struct Links {
    T* before = nullptr;
    T* after = nullptr;
    bool linked = false;
};

/// A list of objects that carry their own links. Adding and removing takes constant time, allocates nothing and
/// cannot fail, so it can be done while a lock is held. The list does not own its members.
template <class T, Links<T> T::*links>
class List {
public:
    bool empty() const noexcept { return first_ == nullptr; }
    T* front() const noexcept { return first_; }
    T* back() const noexcept { return last_; }

    void push_back(T& item) noexcept {
        (item.*links) = {last_, nullptr, true};
        (last_ ? (last_->*links).after : first_) = &item;
        last_ = &item;
    }

    void remove(T& item) noexcept {
        const Links<T> old = std::exchange(item.*links, Links<T>());
        (old.before ? (old.before->*links).after : first_) = old.after;
        (old.after ? (old.after->*links).before : last_) = old.before;
    }

private:
    T* first_ = nullptr;
    T* last_ = nullptr;
};

class Job;
struct Team;

/// Something that a worker can take out of the queue.
class Job {
public:
    explicit Job(Team* helped = nullptr) : team(helped) {}
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;
    virtual ~Job() = default;

    /// Does the work. Returns the exception that nobody else gets to see, or null.
    virtual std::exception_ptr run() noexcept = 0;
    /// Tells whoever waits for the job that it will not run.
    virtual void discard() noexcept {}

    Links<Job> in_queue;
    Links<Job> in_own; ///< in the list of jobs that the worker `owner` submitted
    List<Job, &Job::in_own>* owner = nullptr;
    Team* const team; ///< set for the helpers of a parallel loop, which belong to the caller of the loop
};

using Queue = List<Job, &Job::in_queue>;
using OwnJobs = List<Job, &Job::in_own>;

/// A job without a future.
template <class Work>
class DetachedJob final : public Job {
public:
    template <class... Parts>
    explicit DetachedJob(Parts&&... parts) : work_(std::in_place, std::forward<Parts>(parts)...) {}

    std::exception_ptr run() noexcept override {
        try {
            static_cast<void>(work_());
        } catch (...) {
            return std::current_exception();
        }
        return nullptr;
    }

private:
    Work work_;
};

/// A job with a future. The callable and its arguments are destroyed before the future becomes ready, so whoever
/// gets the result can rely on it.
template <class Work>
class PromisedJob final : public Job {
public:
    using Result = typename Work::Result;

    template <class... Parts>
    explicit PromisedJob(Parts&&... parts)
        : work_(std::in_place, std::in_place, std::forward<Parts>(parts)...), task_([this]() -> Result { return work(); }) {}

    std::future<Result> future() { return task_.get_future(); }

    std::exception_ptr run() noexcept override {
        task_();
        return nullptr;
    }

    void discard() noexcept override {
        work_.reset();
        task_();
    }

private:
    Result work() {
        if (!work_) throw JobDiscarded();
        const struct Release {
            std::optional<Work>& used;
            ~Release() { used.reset(); }
        } release{work_};
        return (*work_)();
    }

    std::optional<Work> work_;
    std::packaged_task<Result()> task_;
};

} // namespace crew::detail
