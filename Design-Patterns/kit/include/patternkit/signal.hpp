#pragma once

/// Observer as a building block: functions are connected to a signal and called when it is emitted.
///
///   Signal<Args...>            for one thread
///   ConcurrentSignal<Args...>  may be connected, disconnected and emitted by several threads at the same time
///   Connection                 keeps a function connected for as long as the connection lives

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace patternkit {

namespace detail {

/// What a connection knows about its signal, whatever the arguments are.
class SignalState {
public:
    virtual void disconnect(const void* slot) noexcept = 0;

protected:
    ~SignalState() = default;
};

/// Values are handed on by reference: every receiver sees the same one and none can take it away.
template <class T>
using Passed = std::conditional_t<std::is_reference_v<T>, T, const T&>;

/// How many messages of any ConcurrentSignal are being delivered further up in this thread.
inline int& message_depth() {
    thread_local int depth = 0;
    return depth;
}

}  // namespace detail

/// Ends the connection in its destructor. The signal may be destroyed before or after it. An empty
/// connection (default constructed, moved from or ended) does nothing. Not to be used by two threads at once.
class [[nodiscard]] Connection {
public:
    Connection() = default;
    Connection(std::weak_ptr<detail::SignalState> state, const void* slot) noexcept
        : state_(std::move(state)), slot_(slot) {}
    Connection(Connection&& other) noexcept
        : state_(std::move(other.state_)), slot_(std::exchange(other.slot_, nullptr)) {}
    Connection& operator=(Connection&& other) noexcept {
        if (this != &other) {
            disconnect();
            state_ = std::move(other.state_);
            slot_ = std::exchange(other.slot_, nullptr);
        }
        return *this;
    }
    ~Connection() { disconnect(); }

    /// The function is not called any more. See the signals for what happens during a message.
    void disconnect() noexcept {
        const void* const slot = std::exchange(slot_, nullptr);
        if (slot == nullptr) return;
        if (const auto state = std::exchange(state_, {}).lock()) state->disconnect(slot);
    }

    /// The function stays connected until the end of the signal; this connection is empty afterwards.
    void release() noexcept { slot_ = nullptr; }

    bool connected() const noexcept { return slot_ != nullptr && !state_.expired(); }

private:
    std::weak_ptr<detail::SignalState> state_;
    const void* slot_ = nullptr;
};

/// For one thread; emit() is const, but it is no mere reading and must not run in two threads at once.
/// Functions may connect and disconnect themselves and others while they are called, emit the signal again and
/// destroy it:
///  - a function that is disconnected is not called any more, not even by the message being delivered;
///  - a function that is connected during a message gets the next one;
///  - every other function gets each message exactly once, in the order of connecting.
/// If functions throw, the others are called nevertheless; then the first exception is thrown to the caller of emit().
template <class... Args>
class Signal {
    static_assert(!(std::is_rvalue_reference_v<Args> || ...), "a value can only be moved to one receiver");

public:
    using Function = std::function<void(detail::Passed<Args>...)>;

    Signal() : state_(std::make_shared<State>()) {}
    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;

    /// Throws std::bad_function_call for an empty function.
    Connection connect(Function function) {
        if (!function) throw std::bad_function_call();
        state_->slots.push_back(std::make_unique<Slot>(Slot{std::move(function), true}));
        return Connection(state_, state_->slots.back().get());
    }

    void emit(detail::Passed<Args>... args) const {
        if (state_->slots.empty()) return;
        const std::shared_ptr<State> state = state_;  // a function may destroy this signal
        const Message message(*state);
        std::exception_ptr first_error;
        // By number and up to the present size, because the list may grow meanwhile.
        for (std::size_t i = 0, count = state->slots.size(); i < count; ++i) {
            const Slot& slot = *state->slots[i];
            if (!slot.active) continue;
            try {
                slot.function(args...);
            } catch (...) {
                if (!first_error) first_error = std::current_exception();
            }
        }
        if (first_error) std::rethrow_exception(first_error);
    }

    /// Number of connected functions.
    std::size_t size() const {
        return static_cast<std::size_t>(std::count_if(state_->slots.begin(), state_->slots.end(),
                                                      [](const auto& slot) { return slot->active; }));
    }

private:
    struct Slot {
        Function function;
        bool active;
    };

    struct State final : detail::SignalState {
        std::vector<std::unique_ptr<Slot>> slots;
        int messages = 0;
        bool has_gaps = false;

        void disconnect(const void* wanted) noexcept override {
            const auto place =
                std::find_if(slots.begin(), slots.end(), [wanted](const auto& slot) { return slot.get() == wanted; });
            if (place == slots.end()) return;
            if (messages > 0) {
                // The function may be running, and the message counts on the places of the others.
                (*place)->active = false;
                has_gaps = true;
                return;
            }
            // Destroyed after the list is in order again: the end of a function may disconnect others.
            const std::unique_ptr<Slot> removed = std::move(*place);
            slots.erase(place);
        }

        void remove_gaps() noexcept {
            has_gaps = false;
            std::size_t kept = 0;
            for (std::size_t i = 0; i < slots.size(); ++i) {
                if (slots[i]->active) std::swap(slots[kept++], slots[i]);
            }
            for (;;) {
                const auto last = std::find_if(slots.rbegin(), slots.rend(), [](const auto& s) { return !s->active; });
                if (last == slots.rend()) return;
                const std::unique_ptr<Slot> removed = std::move(*last);
                slots.erase(std::next(last).base());
            }
        }
    };

    class Message {
    public:
        explicit Message(State& state) : state_(state) { ++state_.messages; }
        ~Message() {
            if (--state_.messages == 0 && state_.has_gaps) state_.remove_gaps();
        }
        Message(const Message&) = delete;
        Message& operator=(const Message&) = delete;

    private:
        State& state_;
    };

    std::shared_ptr<State> state_;
};

/// For several threads. The rules for one message are those of Signal, with these additions:
///  - two messages at the same time may call the same function at the same time;
///  - disconnect() outside of a message returns only when no thread is inside the function any more, so that
///    everything that the function uses may be destroyed afterwards. The function object itself, with what it has
///    captured by value, may live until the messages that are being delivered are over;
///  - disconnect() inside of a message (of any ConcurrentSignal) does not wait, because two functions could wait
///    for each other for ever: another thread may then still be finishing its call.
/// No lock is held while a function runs. Whoever calls disconnect() must not hold a lock that the function needs,
/// because it could wait for ever. The signal itself must not be destroyed while another thread uses it.
template <class... Args>
class ConcurrentSignal {
    static_assert(!(std::is_rvalue_reference_v<Args> || ...), "a value can only be moved to one receiver");

public:
    using Function = std::function<void(detail::Passed<Args>...)>;

    ConcurrentSignal() : state_(std::make_shared<State>()) {}
    ConcurrentSignal(const ConcurrentSignal&) = delete;
    ConcurrentSignal& operator=(const ConcurrentSignal&) = delete;

    /// Throws std::bad_function_call for an empty function.
    Connection connect(Function function) {
        if (!function) throw std::bad_function_call();
        auto slot = std::make_shared<Slot>(std::move(function));
        const void* const address = slot.get();
        std::shared_ptr<const Slots> old;  // released after the lock
        const std::lock_guard<std::mutex> lock(state_->mutex);
        auto changed = std::make_shared<Slots>(*state_->slots);
        changed->push_back(std::move(slot));
        old = std::exchange(state_->slots, std::move(changed));
        return Connection(state_, address);
    }

    void emit(detail::Passed<Args>... args) const {
        // A function may destroy this signal, but connections have to find its state until the message is delivered.
        const std::shared_ptr<State> state = state_;
        // The list is never changed, only replaced. So this one stays as it is, whatever the functions do.
        const std::shared_ptr<const Slots> slots = state->current();
        std::exception_ptr first_error;
        for (const auto& slot : *slots) {
            const Call call(*slot);
            if (!call.allowed()) continue;
            try {
                slot->function(args...);
            } catch (...) {
                if (!first_error) first_error = std::current_exception();
            }
        }
        if (first_error) std::rethrow_exception(first_error);
    }

    /// Number of connected functions at this moment.
    std::size_t size() const { return state_->current()->size(); }

private:
    /// A function together with the number of threads that are inside it.
    class Slot {
    public:
        explicit Slot(Function f) : function(std::move(f)) {}
        const Function function;

        /// False if the function has been disconnected; it must not be called then.
        bool enter() {
            if ((state_.fetch_add(one_call) & ended) == 0) return true;
            leave();
            return false;
        }
        void leave() {
            if (state_.fetch_sub(one_call) != one_call + ended) return;
            // The last call, and a thread may be waiting for that. Because of the lock it either has not looked at the
            // number yet, or it is asleep already and hears the message.
            const std::lock_guard<std::mutex> lock(mutex_);
            idle_.notify_all();
        }
        void end() { state_.fetch_or(ended); }
        void wait_until_idle() {
            std::unique_lock<std::mutex> lock(mutex_);
            idle_.wait(lock, [this] { return state_.load() < one_call; });
        }

    private:
        // Both in one number, so that nobody can enter between the end and the look at the number of calls.
        static constexpr std::size_t ended = 1;
        static constexpr std::size_t one_call = 2;
        std::atomic<std::size_t> state_{0};
        std::mutex mutex_;
        std::condition_variable idle_;
    };
    using Slots = std::vector<std::shared_ptr<Slot>>;

    struct State final : detail::SignalState {
        std::mutex mutex;
        std::shared_ptr<const Slots> slots = std::make_shared<Slots>();

        std::shared_ptr<const Slots> current() {
            const std::lock_guard<std::mutex> lock(mutex);
            return slots;
        }

        void disconnect(const void* wanted) noexcept override {
            std::shared_ptr<Slot> removed;
            std::shared_ptr<const Slots> old;  // both are released after the lock
            {
                const std::lock_guard<std::mutex> lock(mutex);
                const auto place = std::find_if(slots->begin(), slots->end(),
                                                [wanted](const auto& slot) { return slot.get() == wanted; });
                if (place == slots->end()) return;
                removed = *place;
                try {
                    auto changed = std::make_shared<Slots>(*slots);
                    changed->erase(changed->begin() + (place - slots->begin()));
                    old = std::exchange(slots, std::move(changed));
                } catch (...) {
                    // Without memory for a new list the function stays in the old one, but is not active any more.
                }
            }
            removed->end();
            if (detail::message_depth() == 0) removed->wait_until_idle();
        }
    };

    /// Reports to the slot that this thread is inside its function.
    class Call {
    public:
        explicit Call(Slot& slot) : slot_(slot), allowed_(slot.enter()) {
            if (allowed_) ++detail::message_depth();
        }
        ~Call() {
            if (!allowed_) return;
            --detail::message_depth();
            slot_.leave();
        }
        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;
        bool allowed() const { return allowed_; }

    private:
        Slot& slot_;
        const bool allowed_;
    };

    std::shared_ptr<State> state_;
};

}  // namespace patternkit
