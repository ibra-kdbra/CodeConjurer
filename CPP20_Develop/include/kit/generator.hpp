// generator<T>: a coroutine that yields values one after the other.
//
//   kit::generator<int> count(int last) { for (int i = 1; i <= last; ++i) co_yield i; }
//
//   for (int i : count(3)) ...                        in a loop
//   auto g = count(3); while (g.advance()) g.value()  by hand
//
// The program only allocates the memory for the coroutine, usually once.
#ifndef KIT_GENERATOR_HPP
#define KIT_GENERATOR_HPP

#include "check.hpp"
#include "forward.hpp"

#include <concepts>
#include <coroutine>
#include <cstddef>
#include <exception>
#include <iterator>
#include <memory>
#include <type_traits>
#include <utility>

namespace kit {

/// `co_yield elements_of(other)` yields all values of another generator of the same type. The cost of a value does not depend on the depth.
template <class T> struct elements_of {
    generator<T> source;
    explicit elements_of(generator<T>&& other) noexcept : source(std::move(other)) {}
};
template <class T> elements_of(generator<T>&&) -> elements_of<T>;

/// Yields values of the type T, or references if T is a reference.
///
/// The body begins to run at the first `advance()` and stops at each `co_yield` until the next one. An exception in the body reaches the caller
/// of `advance()`, or of `++` in a loop; the generator is finished then. Destroying a generator that is not finished destroys the variables of its body.
///
/// `generator<T>`        a value that is yielded can be moved away by the caller; a named object is copied first
/// `generator<T&>`       the caller gets the object itself
/// `generator<const T&>` nothing is copied, neither named nor temporary objects
///
/// A generator can move to another thread, but only one thread at a time may use it.
template <class T> class [[nodiscard]] generator {
    static_assert(!std::is_rvalue_reference_v<T> && !std::is_void_v<T>);

public:
    using value_type = std::remove_cvref_t<T>;
    using reference = std::conditional_t<std::is_reference_v<T>, T, T&&>;
    class promise_type;

private:
    using handle = std::coroutine_handle<promise_type>;
    using pointer = std::add_pointer_t<std::remove_reference_t<T>>;

public:
    class promise_type {
        friend class generator;
        // Only the outermost generator of a chain uses the first two. `active` is the innermost one, whose body goes on next.
        pointer current_ = nullptr;
        handle active_ = handle::from_promise(*this);
        promise_type* outermost_ = this;
        promise_type* parent_ = nullptr;
        generator* owner_ = nullptr; // the object that holds this generator while it is part of a chain
        std::exception_ptr exception_;

        struct copy_awaiter {
            value_type copy;
            promise_type* outermost;
            constexpr bool await_ready() const noexcept { return false; }
            void await_suspend(handle) noexcept { outermost->current_ = std::addressof(copy); }
            constexpr void await_resume() const noexcept {}
        };
        struct nested_awaiter {
            generator source;
            bool await_ready() const noexcept { return !source.coroutine_ || source.coroutine_.done(); }
            void await_suspend(handle caller) noexcept
            {
                promise_type& nested = source.coroutine_.promise();
                promise_type& parent = caller.promise();
                nested.owner_ = std::addressof(source);
                nested.parent_ = std::addressof(parent);
                nested.outermost_ = parent.outermost_;
                parent.outermost_->active_ = nested.active_;
                // The nested one may itself have been stopped inside of a chain.
                for (promise_type* each = std::addressof(nested.active_.promise()); each != std::addressof(nested); each = each->parent_)
                    each->outermost_ = parent.outermost_;
                parent.outermost_->current_ = std::exchange(nested.current_, nullptr);
                // From now on only the outermost one knows where the chain goes on.
                nested.active_ = source.coroutine_;
            }
            void await_resume() const
            {
                if (source.coroutine_ && source.coroutine_.promise().exception_)
                    std::rethrow_exception(std::exchange(source.coroutine_.promise().exception_, nullptr));
            }
        };
        struct last_awaiter {
            constexpr bool await_ready() const noexcept { return false; }
            void await_suspend(handle finished) noexcept
            {
                promise_type& own = finished.promise();
                if (own.parent_)
                    own.outermost_->active_ = handle::from_promise(*own.parent_);
            }
            constexpr void await_resume() const noexcept {}
        };

    public:
        generator get_return_object() noexcept { return generator(handle::from_promise(*this)); }
        std::suspend_always initial_suspend() const noexcept { return {}; }
        last_awaiter final_suspend() const noexcept { return {}; }
        void return_void() const noexcept {}
        void unhandled_exception() noexcept { exception_ = std::current_exception(); }

        /// A temporary object lives until the body goes on, so its address is enough.
        std::suspend_always yield_value(reference value) noexcept
        {
            outermost_->current_ = std::addressof(value);
            return {};
        }
        /// A named object of a generator of values is copied, so that the caller may move the value away.
        copy_awaiter yield_value(const value_type& value)
            requires(!std::is_reference_v<T> && std::copy_constructible<value_type>)
        {
            return copy_awaiter{value, outermost_};
        }
        nested_awaiter yield_value(elements_of<T> nested) noexcept { return nested_awaiter{std::move(nested.source)}; }

        void await_transform() = delete; // a generator cannot wait for something
    };

    /// Without a coroutine, it is finished.
    generator() noexcept = default;
    generator(generator&& other) noexcept : coroutine_(std::exchange(other.coroutine_, nullptr)) {}
    generator& operator=(generator&& other) noexcept
    {
        generator(std::move(other)).swap(*this);
        return *this;
    }
    ~generator() { destroy(); }
    void swap(generator& other) noexcept { std::swap(coroutine_, other.coroutine_); }
    friend void swap(generator& a, generator& b) noexcept { a.swap(b); }

    /// Runs the body up to the next value. Returns whether there is one. Does nothing if the generator is finished.
    bool advance()
    {
        if (!coroutine_ || coroutine_.done())
            return false;
        promise_type& own = coroutine_.promise();
        own.current_ = nullptr;
        do {
            own.active_.resume();
            if (own.current_)
                return true;
        } while (!coroutine_.done());
        if (own.exception_)
            std::rethrow_exception(std::exchange(own.exception_, nullptr));
        return false;
    }
    /// Is there a value? Not before the first advance() and not after the last value.
    bool has_value() const noexcept { return coroutine_ && !coroutine_.done() && coroutine_.promise().current_; }
    explicit operator bool() const noexcept { return has_value(); }
    /// The value, valid until the next advance(). Contract: has_value().
    reference value() const noexcept
    {
        KIT_EXPECT(has_value(), "this generator has no value now");
        return static_cast<reference>(*coroutine_.promise().current_);
    }

    class iterator {
        friend class generator;
        generator* source_ = nullptr;
        explicit iterator(generator& source) noexcept : source_(std::addressof(source)) {}

    public:
        using value_type = generator::value_type;
        using difference_type = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        iterator() noexcept = default;
        generator::reference operator*() const noexcept { return source_->value(); }
        iterator& operator++()
        {
            source_->advance();
            return *this;
        }
        void operator++(int) { ++*this; }
        friend bool operator==(const iterator& place, std::default_sentinel_t) noexcept { return !place.source_->has_value(); }
    };

    /// For loops and std::ranges. Continues with the current value if there is one, otherwise it advances.
    iterator begin()
    {
        if (!has_value())
            advance();
        return iterator(*this);
    }
    std::default_sentinel_t end() const noexcept { return std::default_sentinel; }

private:
    handle coroutine_;

    explicit generator(handle coroutine) noexcept : coroutine_(coroutine) {}

    // Destroys a chain from the inside to the outside in a loop, because a long chain would be too deep for recursion.
    void destroy() noexcept
    {
        if (!coroutine_)
            return;
        handle each = coroutine_.promise().active_;
        while (each != coroutine_) {
            promise_type* parent = each.promise().parent_;
            each.promise().owner_->coroutine_ = nullptr;
            each.destroy();
            each = handle::from_promise(*parent);
        }
        std::exchange(coroutine_, nullptr).destroy();
    }
};

} // namespace kit

#endif
