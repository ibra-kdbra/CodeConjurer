// What the library keeps about one task. For internal use; State is public.
#pragma once

#include "background_token.h"

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace background {

// The first two are left for one of the last three, which never change any more.
enum class State { waiting, running, succeeded, failed, cancelled };

constexpr bool isFinal(State state) { return state != State::waiting && state != State::running; }

constexpr const char* toString(State state) {
    switch (state) {
        case State::waiting: return "waiting";
        case State::running: return "running";
        case State::succeeded: return "succeeded";
        case State::failed: return "failed";
        case State::cancelled: return "cancelled";
    }
    return "unknown";
}

namespace detail {

class Task;

// A function for the thread that dispatches.
class Callback {
public:
    virtual ~Callback() = default;
    virtual void run(Task& task) = 0;
};

enum class Outcome { success, failure, cancellation };
using Callbacks = std::array<std::unique_ptr<Callback>, 3>;  // by Outcome

inline Outcome outcomeOf(State final) {
    if (final == State::succeeded) return Outcome::success;
    return final == State::failed ? Outcome::failure : Outcome::cancellation;
}

// The mutex of the engine protects everything that changes, with two exceptions: function, value and error belong to
// the worker while the task is running, and later to the one who has the right to the result.
class Task {
public:
    explicit Task(std::string givenName) : name(std::move(givenName)) {}
    virtual ~Task() = default;
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    virtual void callFunction() = 0;
    virtual void dropFunction() = 0;
    virtual void dropValue() {}

    std::string describe() const { return name.empty() ? "task " + std::to_string(number) : "task '" + name + "'"; }

    bool isGiven(Outcome outcome) const { return given[static_cast<std::size_t>(outcome)]; }

    // Whether nobody has the value or can still ask for it.
    bool isValueUnwanted() const { return references == 0 && !isGiven(Outcome::success); }

    // Whether the next dispatch has something to do for a final task. That includes callbacks that will not run: they
    // have to be destroyed there.
    bool needsDispatch() const {
        for (const auto& callback : callbacks)
            if (callback) return true;
        return state == State::failed && !isGiven(Outcome::failure) && !claimed;
    }

    const std::string name;
    const std::shared_ptr<StopSignal> signal = std::make_shared<StopSignal>();
    std::uint64_t number = 0;        // in the order of submission, from 1
    std::uint64_t finishNumber = 0;  // in the order of the ends, from 1
    State state = State::waiting;
    std::exception_ptr error;
    Callbacks callbacks;
    std::array<bool, 3> given{};  // whether there is or was such a callback
    bool claimed = false;         // somebody has asked for the result directly
    std::size_t references = 0;   // handles, where copies of a handle count as one
};

template <typename T>
class ValueTask : public Task {
public:
    using Task::Task;
    void dropValue() override { value.reset(); }

    // Afterwards nothing is left here, also if the move throws.
    T takeValue() {
        struct Reset {
            ~Reset() { value.reset(); }
            std::optional<T>& value;
        } const reset{value};
        return std::move(*value);
    }

    std::optional<T> value;
};

template <>
class ValueTask<void> : public Task {
public:
    using Task::Task;
};

// The result of a function that takes a token or nothing.
template <typename F, typename = void>
struct ResultOfCall {
    static_assert(std::is_invocable_v<F>, "a task is a function that takes nothing or a background::Token");
    using Type = std::invoke_result_t<F>;
};
template <typename F>
struct ResultOfCall<F, std::enable_if_t<std::is_invocable_v<F, Token>>> {
    using Type = std::invoke_result_t<F, Token>;
};

// A returned reference is copied: what it refers to belongs to the task, which has ended.
template <typename F>
using ResultOf = std::decay_t<typename ResultOfCall<std::decay_t<F>>::Type>;

template <typename T, typename F>
class FunctionTask final : public ValueTask<T> {
public:
    template <typename Source>
    FunctionTask(Source&& function, std::string givenName)
        : ValueTask<T>(std::move(givenName)), function_(std::forward<Source>(function)) {}

    void callFunction() override {
        if constexpr (std::is_void_v<T>) call();
        else this->value.emplace(call());
    }
    void dropFunction() override { function_.reset(); }

private:
    decltype(auto) call() {
        if constexpr (std::is_invocable_v<F, Token>) return std::invoke(std::move(*function_), Token(this->signal));
        else return std::invoke(std::move(*function_));
    }

    std::optional<F> function_;
};

// Whether a function object can be empty: pointers, std::function and similar classes. They can be compared with nullptr
// and be set to it. One of the two is not enough: a lambda without captures can be compared, and a class with a
// constructor for any other pointer can be set.
template <typename F, typename = void>
struct CanBeEmpty : std::false_type {};
template <typename F>
struct CanBeEmpty<F, std::enable_if_t<std::is_convertible_v<decltype(std::declval<const F&>() == nullptr), bool>>>
    : std::is_assignable<F&, std::nullptr_t> {};

template <typename F>
bool isEmpty([[maybe_unused]] const F& function) {
    if constexpr (CanBeEmpty<F>::value) return function == nullptr;
    else return false;
}

template <typename F>
void refuseEmpty(const F& function, const char* what) {
    if (isEmpty(function)) throw std::invalid_argument(std::string(what) + " is an empty function object");
}

}  // namespace detail

// The message of an exception, for logs and the screen.
inline std::string messageOf(const std::exception_ptr& error) {
    if (!error) return "no error";
    try {
        std::rethrow_exception(error);
    } catch (const std::exception& exception) {
        return exception.what();
    } catch (...) {
        return "an exception of an unknown type";
    }
}

}  // namespace background
