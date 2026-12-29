// optional<T>: a value or nothing. optional<T&>: a reference or nothing.
// compact_optional<T, Rule>: the same without a flag, one of the values means "empty".
//
// Where nothing else is said, everything behaves as in std::optional.
#ifndef KIT_OPTIONAL_HPP
#define KIT_OPTIONAL_HPP

#include "check.hpp"
#include "detail/invoke.hpp"
#include "forward.hpp"

#include <bit>
#include <concepts>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

namespace kit {

/// "No value", for every optional: `optional<int> a = none;`
struct none_t {
    explicit constexpr none_t(int) noexcept {}
};
inline constexpr none_t none{0};

/// Thrown by the checked access to a value that is not there.
class no_value : public std::exception {
public:
    const char* what() const noexcept override { return "kit: there is no value"; }
};

namespace detail {

struct nil {};
struct from_call_t {};

template <class T> inline constexpr bool holds_reference = false;
template <class T> inline constexpr bool holds_reference<optional<T&>> = true;

// The optional for a result: references stay references, temporary objects are moved into it.
template <class Result>
using optional_result =
    optional<std::conditional_t<std::is_lvalue_reference_v<Result>, Result, std::remove_cv_t<std::remove_reference_t<Result>>>>;

template <class Self, class Function> constexpr auto apply_to(Self&& self, Function&& function)
{
    using result = std::invoke_result_t<Function, decltype(*std::forward<Self>(self))>;
    if constexpr (std::is_void_v<result>) {
        if (self.has_value())
            detail::invoke(std::forward<Function>(function), *std::forward<Self>(self));
    } else {
        static_assert(!std::is_lvalue_reference_v<result> || std::is_lvalue_reference_v<Self> ||
                          holds_reference<std::remove_cvref_t<Self>>,
                      "apply: this function returns a reference, and the optional is a temporary object. "
                      "The reference could outlive its object. Give the optional a name first.");
        if (self.has_value())
            return optional_result<result>(from_call_t{}, std::forward<Function>(function), *std::forward<Self>(self));
        return optional_result<result>();
    }
}

template <class Self, class Function> constexpr auto chain_to(Self&& self, Function&& function)
{
    using result = std::remove_cvref_t<std::invoke_result_t<Function, decltype(*std::forward<Self>(self))>>;
    static_assert(is_optional<result>, "and_then: the function has to return an optional; apply takes any function");
    if (self.has_value())
        return result(detail::invoke(std::forward<Function>(function), *std::forward<Self>(self)));
    return result();
}

// What all kinds of optionals can do. Self has has_value() and the four forms of operator*.
template <class Self> class optional_operations {
    constexpr Self& self() & noexcept { return static_cast<Self&>(*this); }
    constexpr const Self& self() const& noexcept { return static_cast<const Self&>(*this); }
    constexpr Self&& self() && noexcept { return static_cast<Self&&>(*this); }
    constexpr const Self&& self() const&& noexcept { return static_cast<const Self&&>(*this); }

    constexpr void demand() const
    {
        if (!self().has_value())
            throw no_value();
    }

public:
    /// Is there a value?
    constexpr explicit operator bool() const noexcept { return self().has_value(); }

    /// The value. Throws no_value if there is none.
    constexpr decltype(auto) value() & { return demand(), *self(); }
    constexpr decltype(auto) value() const& { return demand(), *self(); }
    constexpr decltype(auto) value() && { return demand(), *std::move(*this).self(); }
    constexpr decltype(auto) value() const&& { return demand(), *std::move(*this).self(); }

    /// A copy of the value, or `other` if there is none.
    template <class Other> constexpr auto value_or(Other&& other) const&
    {
        using result = typename Self::value_type;
        return self().has_value() ? result(*self()) : static_cast<result>(std::forward<Other>(other));
    }
    template <class Other> constexpr auto value_or(Other&& other) &&
    {
        using result = typename Self::value_type;
        return self().has_value() ? result(*std::move(*this).self()) : static_cast<result>(std::forward<Other>(other));
    }

    /// A copy of the value, or the result of `function()`, which is only called if there is none.
    template <class Function> constexpr auto value_or_call(Function&& function) const&
    {
        using result = typename Self::value_type;
        return self().has_value() ? result(*self()) : static_cast<result>(detail::invoke(std::forward<Function>(function)));
    }
    template <class Function> constexpr auto value_or_call(Function&& function) &&
    {
        using result = typename Self::value_type;
        return self().has_value() ? result(*std::move(*this).self())
                                  : static_cast<result>(detail::invoke(std::forward<Function>(function)));
    }

    /// Is there a value, and is `condition(value)` true?
    template <class Condition> constexpr bool holds_and(Condition&& condition) const
    {
        return self().has_value() && static_cast<bool>(detail::invoke(std::forward<Condition>(condition), *self()));
    }

    /// Calls `function(value)` if there is a value. Returns an optional with the result, an optional that refers to the
    /// same object if the result is a reference, or nothing if the function returns nothing.
    template <class Function> constexpr auto apply(Function&& function) & { return apply_to(self(), std::forward<Function>(function)); }
    template <class Function> constexpr auto apply(Function&& function) const& { return apply_to(self(), std::forward<Function>(function)); }
    template <class Function> constexpr auto apply(Function&& function) &&
    {
        return apply_to(std::move(*this).self(), std::forward<Function>(function));
    }
    template <class Function> constexpr auto apply(Function&& function) const&&
    {
        return apply_to(std::move(*this).self(), std::forward<Function>(function));
    }

    /// Like apply, for a function that returns an optional itself. The result is this optional.
    template <class Function> constexpr auto and_then(Function&& function) & { return chain_to(self(), std::forward<Function>(function)); }
    template <class Function> constexpr auto and_then(Function&& function) const& { return chain_to(self(), std::forward<Function>(function)); }
    template <class Function> constexpr auto and_then(Function&& function) &&
    {
        return chain_to(std::move(*this).self(), std::forward<Function>(function));
    }
};

// May an optional<T> be made from an optional<U>? Not if T can take the whole optional<U> itself.
template <class T, class U>
inline constexpr bool takes_optional =
    std::is_constructible_v<T, optional<U>&> || std::is_constructible_v<T, const optional<U>&> ||
    std::is_constructible_v<T, optional<U>> || std::is_convertible_v<optional<U>&, T> ||
    std::is_convertible_v<const optional<U>&, T> || std::is_convertible_v<optional<U>, T>;

template <class U, class T>
concept value_for = std::is_constructible_v<T, U> && !std::same_as<std::remove_cvref_t<U>, optional<T>> &&
                    !std::same_as<std::remove_cvref_t<U>, std::in_place_t> && !std::same_as<std::remove_cvref_t<U>, none_t> &&
                    !std::same_as<std::remove_cvref_t<U>, from_call_t>;

} // namespace detail

/// A value of the type T or no value. Copying, moving and destroying are trivial if they are for T.
template <class T> class optional : public detail::optional_operations<optional<T>> {
    static_assert(std::is_object_v<T> && !std::is_array_v<T> && std::is_destructible_v<T>, "optional<T>: T must be a type of objects");
    static_assert(!std::same_as<std::remove_cv_t<T>, none_t> && !std::same_as<std::remove_cv_t<T>, std::in_place_t>);

    union {
        detail::nil nil_;
        std::remove_const_t<T> value_;
    };
    bool full_;

    template <class... Arguments> constexpr void construct(Arguments&&... arguments)
    {
        std::construct_at(std::addressof(value_), std::forward<Arguments>(arguments)...);
        full_ = true;
    }
    template <class Other> constexpr void take(Other&& other)
    {
        if (!other.has_value())
            reset();
        else if (full_)
            value_ = *std::forward<Other>(other);
        else
            construct(*std::forward<Other>(other));
    }

public:
    using value_type = std::remove_cv_t<T>;

    constexpr optional() noexcept : nil_{}, full_(false) {}
    constexpr optional(none_t) noexcept : optional() {}

    constexpr optional(const optional&)
        requires std::is_trivially_copy_constructible_v<T>
    = default;
    constexpr optional(const optional& other) noexcept(std::is_nothrow_copy_constructible_v<T>)
        requires(std::is_copy_constructible_v<T> && !std::is_trivially_copy_constructible_v<T>)
        : optional()
    {
        if (other.full_)
            construct(other.value_);
    }
    constexpr optional(optional&&)
        requires std::is_trivially_move_constructible_v<T>
    = default;
    constexpr optional(optional&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
        requires(std::is_move_constructible_v<T> && !std::is_trivially_move_constructible_v<T>)
        : optional()
    {
        if (other.full_)
            construct(std::move(other.value_));
    }

    /// From a value, or from anything that a T can be made of.
    template <class U = T>
        requires detail::value_for<U, T>
    constexpr explicit(!std::is_convertible_v<U, T>) optional(U&& value) noexcept(std::is_nothrow_constructible_v<T, U>)
        : value_(std::forward<U>(value)), full_(true)
    {
    }
    /// The value is made in place from these arguments.
    template <class... Arguments>
        requires std::is_constructible_v<T, Arguments...>
    constexpr explicit optional(std::in_place_t, Arguments&&... arguments) : value_(std::forward<Arguments>(arguments)...), full_(true)
    {
    }
    // For the library: the value is the result of a call, without a move.
    template <class Function, class... Arguments>
    constexpr explicit optional(detail::from_call_t, Function&& function, Arguments&&... arguments)
        : value_(detail::invoke(std::forward<Function>(function), std::forward<Arguments>(arguments)...)), full_(true)
    {
    }

    /// From an optional of another type.
    template <class U>
        requires(!std::same_as<T, U> && std::is_constructible_v<T, const U&> && !detail::takes_optional<T, U>)
    constexpr explicit(!std::is_convertible_v<const U&, T>) optional(const optional<U>& other) : optional()
    {
        if (other.has_value())
            construct(*other);
    }
    template <class U>
        requires(!std::same_as<T, U> && std::is_constructible_v<T, U> && !detail::takes_optional<T, U>)
    constexpr explicit(!std::is_convertible_v<U, T>) optional(optional<U>&& other) : optional()
    {
        if (other.has_value())
            construct(*std::move(other));
    }

    constexpr ~optional()
        requires std::is_trivially_destructible_v<T>
    = default;
    constexpr ~optional() { reset(); }

    constexpr optional& operator=(none_t) noexcept
    {
        reset();
        return *this;
    }
    constexpr optional& operator=(const optional&)
        requires(std::is_trivially_copy_constructible_v<T> && std::is_trivially_copy_assignable_v<T> && std::is_trivially_destructible_v<T>)
    = default;
    constexpr optional& operator=(const optional& other)
        noexcept(std::is_nothrow_copy_constructible_v<T> && std::is_nothrow_copy_assignable_v<T>)
        requires(std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T> &&
                 !(std::is_trivially_copy_constructible_v<T> && std::is_trivially_copy_assignable_v<T> && std::is_trivially_destructible_v<T>))
    {
        take(other);
        return *this;
    }
    constexpr optional& operator=(optional&&)
        requires(std::is_trivially_move_constructible_v<T> && std::is_trivially_move_assignable_v<T> && std::is_trivially_destructible_v<T>)
    = default;
    constexpr optional& operator=(optional&& other)
        noexcept(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>)
        requires(std::is_move_constructible_v<T> && std::is_move_assignable_v<T> &&
                 !(std::is_trivially_move_constructible_v<T> && std::is_trivially_move_assignable_v<T> && std::is_trivially_destructible_v<T>))
    {
        take(std::move(other));
        return *this;
    }
    /// Assigns to the value that is there, or makes a new one. If that throws, there is still a value, or still none.
    /// Not for a scalar type itself, whose values become an optional first: otherwise `= {}` would store 0 and not make the optional empty.
    template <class U = T>
        requires(detail::value_for<U, T> && std::is_assignable_v<T&, U> && !(std::is_scalar_v<T> && std::same_as<T, std::decay_t<U>>))
    constexpr optional& operator=(U&& value)
    {
        if (full_)
            value_ = std::forward<U>(value);
        else
            construct(std::forward<U>(value));
        return *this;
    }
    template <class U>
        requires(!std::same_as<T, U> && std::is_constructible_v<T, const U&> && std::is_assignable_v<T&, const U&> && !detail::takes_optional<T, U>)
    constexpr optional& operator=(const optional<U>& other)
    {
        take(other);
        return *this;
    }
    template <class U>
        requires(!std::same_as<T, U> && std::is_constructible_v<T, U> && std::is_assignable_v<T&, U> && !detail::takes_optional<T, U>)
    constexpr optional& operator=(optional<U>&& other)
    {
        take(std::move(other));
        return *this;
    }

    /// Ends the old value and makes a new one from these arguments. If that throws, the optional is empty.
    template <class... Arguments>
        requires std::is_constructible_v<T, Arguments...>
    constexpr T& emplace(Arguments&&... arguments)
    {
        reset();
        construct(std::forward<Arguments>(arguments)...);
        return value_;
    }

    /// Ends the value, if there is one.
    constexpr void reset() noexcept
    {
        if (!full_)
            return;
        full_ = false;
        std::destroy_at(std::addressof(value_));
        std::construct_at(std::addressof(nil_));
    }

    constexpr bool has_value() const noexcept { return full_; }

    /// The value. Contract: there is one.
    constexpr T& operator*() & noexcept { return checked(), value_; }
    constexpr const T& operator*() const& noexcept { return checked(), value_; }
    constexpr T&& operator*() && noexcept { return checked(), std::move(value_); }
    constexpr const T&& operator*() const&& noexcept { return checked(), std::move(value_); }
    constexpr T* operator->() noexcept { return checked(), std::addressof(value_); }
    constexpr const T* operator->() const noexcept { return checked(), std::addressof(value_); }

    friend constexpr void swap(optional& a, optional& b) noexcept(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_swappable_v<T>)
        requires(std::is_move_constructible_v<T> && std::is_swappable_v<T>)
    {
        if (a.full_ && b.full_) {
            using std::swap;
            swap(a.value_, b.value_);
        } else if (a.full_ || b.full_) {
            optional& from = a.full_ ? a : b;
            optional& to = a.full_ ? b : a;
            to.construct(std::move(from.value_));
            from.reset();
        }
    }

private:
    constexpr void checked() const noexcept { KIT_EXPECT(full_, "this optional has no value"); }
};

template <class T> optional(T) -> optional<T>;

/// A reference to an object or nothing. It does not own the object. Assigning lets it refer to another object, it never
/// changes the object. A constant optional<T&> still gives a T&, like a constant pointer.
template <class T> class optional<T&> : public detail::optional_operations<optional<T&>> {
    T* object_ = nullptr;

public:
    using value_type = std::remove_cv_t<T>;

    constexpr optional() noexcept = default;
    constexpr optional(none_t) noexcept {}
    /// Refers to this object. Temporary objects are refused.
    template <class U>
        requires(std::is_convertible_v<U*, T*> && !detail::is_optional<std::remove_cv_t<U>>)
    constexpr optional(U& object) noexcept : object_(std::addressof(object))
    {
    }
    template <class U>
        requires(std::is_convertible_v<U*, T*> && !detail::is_optional<std::remove_cv_t<U>>)
    constexpr optional(const U&&) = delete;
    /// From a reference to something that is also a T, for example from optional<T&> to optional<const T&>.
    template <class U>
        requires(!std::same_as<T, U> && std::is_convertible_v<U*, T*>)
    constexpr optional(optional<U&> other) noexcept : object_(other ? std::addressof(*other) : nullptr)
    {
    }
    template <class Function, class... Arguments>
    constexpr explicit optional(detail::from_call_t, Function&& function, Arguments&&... arguments)
        : object_(std::addressof(detail::invoke(std::forward<Function>(function), std::forward<Arguments>(arguments)...)))
    {
    }

    constexpr T& emplace(T& object) noexcept { return object_ = std::addressof(object), object; }
    constexpr void reset() noexcept { object_ = nullptr; }
    constexpr bool has_value() const noexcept { return object_ != nullptr; }
    constexpr T& operator*() const noexcept
    {
        KIT_EXPECT(object_, "this optional has no value");
        return *object_;
    }
    constexpr T* operator->() const noexcept { return std::addressof(**this); }
    /// The address of the object or nullptr.
    constexpr T* address() const noexcept { return object_; }
    friend constexpr void swap(optional& a, optional& b) noexcept { std::swap(a.object_, b.object_); }
};

// ---- without a flag ----

/// Rule: a floating point number that is not a number (NaN) means "empty". This also holds with -ffast-math.
template <std::floating_point T> struct nan_is_empty {
    static_assert(std::numeric_limits<T>::has_quiet_NaN);
    static constexpr T empty_value() noexcept { return std::numeric_limits<T>::quiet_NaN(); }
    static constexpr bool is_empty(const T& value) noexcept
    {
        if constexpr (sizeof(T) == 4 && std::numeric_limits<T>::is_iec559)
            return (std::bit_cast<std::uint32_t>(value) & 0x7fffffffu) > 0x7f800000u;
        else if constexpr (sizeof(T) == 8 && std::numeric_limits<T>::is_iec559)
            return (std::bit_cast<std::uint64_t>(value) & 0x7fffffffffffffffu) > 0x7ff0000000000000u;
        else
            return value != value;
    }
};

/// Rule: this one value means "empty".
template <auto Value> struct value_is_empty {
    static constexpr auto empty_value() noexcept { return Value; }
    template <class T> static constexpr bool is_empty(const T& value) noexcept { return value == static_cast<T>(Value); }
};

namespace detail {
struct no_rule;
template <class T> struct default_rule {
    using type = no_rule;
};
template <std::floating_point T> struct default_rule<T> {
    using type = nan_is_empty<T>;
};
} // namespace detail

/// An optional of the size of its value. The Rule has two static functions: `empty_value()` gives the value that means
/// "empty", `is_empty(value)` recognizes it. Storing such a value makes the optional empty.
///
/// Floating point numbers have a rule, NaN is empty. For other types it has to be named: `compact_optional<int, value_is_empty<-1>>`.
template <class T, class Rule = typename detail::default_rule<T>::type>
class compact_optional : public detail::optional_operations<compact_optional<T, Rule>> {
    static_assert(!std::same_as<Rule, detail::no_rule>, "compact_optional<T, Rule>: there is no rule for this type, which value means empty?");
    static_assert(std::is_object_v<T> && !std::is_const_v<T>);
    T value_;

public:
    using value_type = T;
    using rule = Rule;

    constexpr compact_optional() : value_(Rule::empty_value()) {}
    constexpr compact_optional(none_t) : compact_optional() {}
    template <class U = T>
        requires(std::is_constructible_v<T, U> && !std::same_as<std::remove_cvref_t<U>, compact_optional> && !std::same_as<std::remove_cvref_t<U>, none_t>)
    constexpr explicit(!std::is_convertible_v<U, T>) compact_optional(U&& value) : value_(std::forward<U>(value))
    {
    }

    /// If making the new value throws, the optional is empty.
    template <class... Arguments>
        requires std::is_constructible_v<T, Arguments...>
    constexpr T& emplace(Arguments&&... arguments)
    {
        reset();
        value_ = T(std::forward<Arguments>(arguments)...);
        return value_;
    }
    constexpr void reset() { value_ = T(Rule::empty_value()); }
    constexpr bool has_value() const noexcept { return !Rule::is_empty(value_); }

    /// The value. Contract: there is one. Whoever changes it to the value that means "empty" makes the optional empty.
    constexpr T& operator*() & noexcept { return checked(), value_; }
    constexpr const T& operator*() const& noexcept { return checked(), value_; }
    constexpr T&& operator*() && noexcept { return checked(), std::move(value_); }
    constexpr const T&& operator*() const&& noexcept { return checked(), std::move(value_); }
    constexpr T* operator->() noexcept { return checked(), std::addressof(value_); }
    constexpr const T* operator->() const noexcept { return checked(), std::addressof(value_); }

private:
    constexpr void checked() const noexcept { KIT_EXPECT(has_value(), "this optional has no value"); }
};

} // namespace kit

#endif
