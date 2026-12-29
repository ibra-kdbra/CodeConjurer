// signal<Arguments...>: an event with any number of receivers. subscription: keeps one of them connected while it lives.
//
//   kit::signal<int> changed;
//   kit::subscription s = changed.subscribe([](int value) { ... });
//   changed.emit(5);
//
// While an event is emitted, a receiver may do everything: end its own subscription or another one, subscribe new receivers, emit the signal
// again, and move or destroy the signal. A receiver that was removed is not called any more, a new one is called from the next emission on.
//
// Threads: there is no hidden shared data, so different signals can be used in different threads. One signal, together with its subscriptions,
// needs a lock of the user if several threads use it.
#ifndef KIT_SIGNAL_HPP
#define KIT_SIGNAL_HPP

#include "check.hpp"
#include "forward.hpp"

#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace kit {
namespace detail {

class receiver_list;

// One receiver. It belongs to the list of its signal and to its subscription, and ends when both have let it go.
class receiver_base {
    friend class receiver_list;
    receiver_base* previous_ = nullptr;
    receiver_base* next_ = nullptr;
    receiver_list* list_ = nullptr;
    bool subscribed_ = true;
    bool dropping_ = false; // is drop() running?

public:
    receiver_base() = default;
    receiver_base(const receiver_base&) = delete;
    receiver_base& operator=(const receiver_base&) = delete;
    virtual ~receiver_base() = default;
    // Destroys the function, but not the receiver.
    virtual void drop() noexcept = 0;

    inline bool is_connected() const noexcept;
    inline void end_subscription() noexcept;
};

// The receivers of one signal. It ends when the signal has let it go and no emission is running.
class receiver_list {
    receiver_base* first_ = nullptr;
    receiver_base* last_ = nullptr;
    std::size_t emissions_ = 0; // how many are running, one inside of the other
    std::size_t living_ = 0;
    bool has_signal_ = true;
    bool has_ended_ = false; // are there receivers to remove?

    static void let_go(receiver_base* each) noexcept
    {
        // The function may own anything, also the subscription of this receiver or the signal itself.
        each->list_ = nullptr;
        if (each->subscribed_) {
            each->dropping_ = true;
            each->drop();
            each->dropping_ = false;
        }
        if (!each->subscribed_)
            delete each;
    }
    // Takes the receivers out that have ended, or all of them, and lets them go when the list is complete again.
    void clean(bool all) noexcept
    {
        has_ended_ = false;
        receiver_base* removed = nullptr;
        for (receiver_base* each = first_; each;) {
            receiver_base* const next = each->next_;
            if (all || !each->subscribed_) {
                (each->previous_ ? each->previous_->next_ : first_) = next;
                (next ? next->previous_ : last_) = each->previous_;
                each->next_ = removed;
                removed = each;
            }
            each = next;
        }
        // Until here nobody else's code has run.
        while (removed) {
            receiver_base* const next = removed->next_;
            let_go(removed);
            removed = next;
        }
    }
    void settle() noexcept
    {
        // Counts as an emission, so that nothing that happens now comes back to this place.
        ++emissions_;
        while (has_ended_ || (!has_signal_ && first_))
            clean(!has_signal_);
        --emissions_;
        if (!has_signal_)
            delete this;
    }

public:
    receiver_list() = default;
    receiver_list(const receiver_list&) = delete;
    receiver_list& operator=(const receiver_list&) = delete;

    void add(receiver_base* receiver) noexcept
    {
        receiver->list_ = this;
        receiver->previous_ = last_;
        (last_ ? last_->next_ : first_) = receiver;
        last_ = receiver;
        ++living_;
    }
    void ended(receiver_base&) noexcept
    {
        --living_;
        has_ended_ = true;
        if (emissions_ == 0)
            settle();
    }
    void signal_ended() noexcept
    {
        has_signal_ = false;
        if (emissions_ == 0)
            settle();
    }
    std::size_t size() const noexcept { return living_; }
    bool has_signal() const noexcept { return has_signal_; }

    // Calls call(receiver) for all that are there at the beginning.
    template <class Call> void emit(Call&& call)
    {
        struct running {
            receiver_list* list;
            explicit running(receiver_list* own) noexcept : list(own) { ++list->emissions_; }
            running(const running&) = delete;
            running& operator=(const running&) = delete;
            ~running()
            {
                if (--list->emissions_ == 0 && (list->has_ended_ || !list->has_signal_))
                    list->settle();
            }
        } guard(this);
        // Receivers stay in the list until the outermost emission ends, so these addresses stay valid.
        receiver_base* const last = last_;
        for (receiver_base* each = first_; each; each = each->next_) {
            if (!has_signal_)
                break;
            if (each->subscribed_)
                call(*each);
            if (each == last)
                break;
        }
    }
};

inline bool receiver_base::is_connected() const noexcept { return list_ && list_->has_signal(); }
inline void receiver_base::end_subscription() noexcept
{
    subscribed_ = false;
    if (list_)
        list_->ended(*this);
    else if (!dropping_)
        delete this;
}

// A value reaches each receiver as a constant reference: no copy is made, and no receiver can move it away from the others.
template <class T> using passed_as = std::conditional_t<std::is_lvalue_reference_v<T>, T, const T&>;

template <class... Arguments> class receiver : public receiver_base {
public:
    virtual void call(passed_as<Arguments>... arguments) = 0;
};
template <class Function, class... Arguments> class receiver_with final : public receiver<Arguments...> {
    std::optional<Function> function_;

public:
    template <class Source> explicit receiver_with(Source&& source) : function_(std::in_place, std::forward<Source>(source)) {}
    void drop() noexcept override { function_.reset(); }
    void call(passed_as<Arguments>... arguments) override { static_cast<void>(std::invoke(*function_, arguments...)); }
};

} // namespace detail

/// Keeps a receiver connected to its signal. When it is destroyed or reset, the receiver is removed. It can outlive the signal.
class [[nodiscard]] subscription {
    detail::receiver_base* receiver_ = nullptr;

    template <class... Arguments> friend class signal;
    explicit subscription(detail::receiver_base* receiver) noexcept : receiver_(receiver) {}

public:
    subscription() noexcept = default;
    subscription(subscription&& other) noexcept : receiver_(std::exchange(other.receiver_, nullptr)) {}
    subscription& operator=(subscription&& other) noexcept
    {
        subscription moved(std::move(other));
        std::swap(receiver_, moved.receiver_);
        return *this;
    }
    ~subscription() { reset(); }

    /// Removes the receiver. If it is running just now, its function is destroyed when the emission is over.
    void reset() noexcept
    {
        if (detail::receiver_base* const old = std::exchange(receiver_, nullptr))
            old->end_subscription();
    }
    /// Is there a receiver, and does its signal still exist?
    bool is_connected() const noexcept { return receiver_ && receiver_->is_connected(); }
};

/// Many subscriptions, also of different signals. They end together.
class subscriptions {
    std::vector<subscription> all_;

public:
    subscriptions() noexcept = default;
    subscriptions(subscriptions&& other) noexcept : all_(std::exchange(other.all_, {})) {}
    subscriptions& operator=(subscriptions&& other) noexcept
    {
        std::vector<subscription> old = std::exchange(all_, std::exchange(other.all_, {}));
        return *this;
    }
    ~subscriptions() { clear(); }

    void add(subscription&& one) { all_.push_back(std::move(one)); }
    subscriptions& operator+=(subscription&& one) { return add(std::move(one)), *this; }
    std::size_t size() const noexcept { return all_.size(); }
    bool empty() const noexcept { return all_.empty(); }
    /// Ends all of them.
    void clear() noexcept { std::vector<subscription> old = std::exchange(all_, {}); }
};

/// The event. An argument of a value type reaches all receivers as the same constant object, without a copy; a receiver that wants its own takes it
/// by value. Arguments that are references are passed on. A signal without receivers allocates nothing. It can be moved, the subscriptions follow.
template <class... Arguments> class signal {
    static_assert(((!std::is_rvalue_reference_v<Arguments> && !std::is_void_v<Arguments>)&&...),
                  "signal: an argument cannot be an rvalue reference, because the first receiver would take the value away from the others");
    detail::receiver_list* list_ = nullptr;

public:
    signal() noexcept = default;
    signal(signal&& other) noexcept : list_(std::exchange(other.list_, nullptr)) {}
    /// The receivers that this signal had are disconnected.
    signal& operator=(signal&& other) noexcept
    {
        signal moved(std::move(other));
        std::swap(list_, moved.list_);
        return *this;
    }
    ~signal()
    {
        if (list_)
            std::exchange(list_, nullptr)->signal_ended();
    }

    /// Adds a receiver behind the others: anything that can be called with the arguments. Its result is ignored. If something throws, nothing changes.
    template <class Function>
        requires std::invocable<std::decay_t<Function>&, detail::passed_as<Arguments>...>
    subscription subscribe(Function&& function)
    {
        using stored = std::decay_t<Function>;
        if constexpr (std::is_pointer_v<stored>) {
            const stored pointer = function;
            KIT_EXPECT(pointer != nullptr, "a receiver needs a function");
        }
        auto receiver = std::make_unique<detail::receiver_with<stored, Arguments...>>(std::forward<Function>(function));
        if (!list_)
            list_ = new detail::receiver_list;
        list_->add(receiver.get());
        return subscription(receiver.release());
    }
    /// Adds a member function of an object. The object must live as long as the subscription.
    template <class Object, class Member>
        requires(std::is_member_function_pointer_v<Member> && std::invocable<Member, Object&, detail::passed_as<Arguments>...>)
    subscription subscribe(Object& object, Member member)
    {
        KIT_EXPECT(member != nullptr, "a receiver needs a function");
        return subscribe([address = std::addressof(object), member](detail::passed_as<Arguments>... arguments) {
            static_cast<void>(std::invoke(member, *address, arguments...));
        });
    }

    /// Calls all receivers in the order of their subscription. If one throws, the emission ends, the caller gets the exception, and the signal stays
    /// as it is.
    void emit(detail::passed_as<Arguments>... arguments)
    {
        if (list_)
            list_->emit([&](detail::receiver_base& each) { static_cast<detail::receiver<Arguments...>&>(each).call(arguments...); });
    }
    void operator()(detail::passed_as<Arguments>... arguments) { emit(arguments...); }

    /// How many receivers are connected?
    std::size_t size() const noexcept { return list_ ? list_->size() : 0; }
    bool empty() const noexcept { return size() == 0; }

    void swap(signal& other) noexcept { std::swap(list_, other.list_); }
    friend void swap(signal& a, signal& b) noexcept { a.swap(b); }
};

} // namespace kit

#endif
