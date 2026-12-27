#pragma once

#include <exception>
#include <functional>
#include <optional>
#include <type_traits>
#include <utility>

#include "crew/detail/callable.hpp"

namespace crew {

/// What became of a job: its result, or the exception that ended it.
template <class Result>
class Outcome {
public:
    explicit Outcome(std::exception_ptr error) : error_(std::move(error)) {}
    template <class Value, class = std::enable_if_t<std::is_constructible_v<Result, Value&&>>>
    Outcome(std::in_place_t, Value&& value) : value_(std::in_place, std::forward<Value>(value)) {}

    /// Whether the job returned normally.
    explicit operator bool() const noexcept { return value_.has_value(); }
    /// The exception, or null.
    const std::exception_ptr& error() const noexcept { return error_; }

    /// The result. Throws the exception of the job if there is none.
    Result& value() & { return check(), *value_; }
    const Result& value() const& { return check(), *value_; }
    Result&& value() && { return check(), std::move(*value_); }

private:
    void check() const {
        if (!value_) std::rethrow_exception(error_);
    }

    std::optional<Result> value_;
    std::exception_ptr error_;
};

/// The same for a job that returns a reference.
template <class Result>
class Outcome<Result&> {
public:
    explicit Outcome(std::exception_ptr error) : error_(std::move(error)) {}
    Outcome(std::in_place_t, Result& value) : value_(&value) {}

    explicit operator bool() const noexcept { return value_ != nullptr; }
    const std::exception_ptr& error() const noexcept { return error_; }
    Result& value() const {
        if (!value_) std::rethrow_exception(error_);
        return *value_;
    }

private:
    Result* value_ = nullptr;
    std::exception_ptr error_;
};

/// The same for a job without a result.
template <>
class Outcome<void> {
public:
    Outcome() = default;
    explicit Outcome(std::exception_ptr error) : error_(std::move(error)) {}

    explicit operator bool() const noexcept { return !error_; }
    const std::exception_ptr& error() const noexcept { return error_; }
    void value() const {
        if (error_) std::rethrow_exception(error_);
    }

private:
    std::exception_ptr error_;
};

namespace detail {

template <class Job, class FollowUp>
class Followed {
public:
    template <class J, class F>
    Followed(std::in_place_t, J&& job, F&& follow_up)
        : job_(std::forward<J>(job)), follow_up_(std::forward<F>(follow_up)) {}

    template <class... Args, class = std::enable_if_t<std::is_invocable_v<Job, Args...>>>
    decltype(auto) operator()(Args&&... args) {
        using Result = std::invoke_result_t<Job, Args...>;
        static_assert(std::is_invocable_v<FollowUp, Outcome<Result>>,
                      "the follow-up has to be callable with crew::Outcome<result of the job>");
        return std::invoke(std::move(follow_up_), run<Result>(std::forward<Args>(args)...));
    }

private:
    template <class Result, class... Args>
    Outcome<Result> run(Args&&... args) {
        std::exception_ptr error;
        try {
            if constexpr (std::is_void_v<Result>) {
                std::invoke(std::move(job_), std::forward<Args>(args)...);
                return Outcome<void>();
            } else {
                return Outcome<Result>(std::in_place, std::invoke(std::move(job_), std::forward<Args>(args)...));
            }
        } catch (...) {
            error = std::current_exception();
        }
        return Outcome<Result>(std::move(error));
    }

    Job job_;
    FollowUp follow_up_;
};

} // namespace detail

/// Ties a follow-up to a job. The two make one new job, for any way of submitting: the follow-up runs directly after
/// the job on the same thread and receives an Outcome, whether the job returned or threw. What the follow-up returns
/// or throws is the result of the whole. Throws EmptyJob if one of the two is empty.
template <class Job, class FollowUp>
auto followed_by(Job&& job, FollowUp&& follow_up) {
    detail::refuse_empty(job);
    detail::refuse_empty(follow_up);
    return detail::Followed<std::decay_t<Job>, std::decay_t<FollowUp>>(std::in_place, std::forward<Job>(job),
                                                                       std::forward<FollowUp>(follow_up));
}

} // namespace crew
