// strong<Self, T, Tags...>: a type of its own around a value, so that a length is no price although both are stored as a double.
//
//   struct Meters : kit::strong<Meters, double, kit::printable, kit::addable> { using strong::strong; };
//
// Output needs one of the headers stream.hpp, format.hpp and fmt.hpp, a hash needs hash.hpp, serialization needs serialize.hpp.
#ifndef KIT_STRONG_HPP
#define KIT_STRONG_HPP

#include "detail/name.hpp"
#include "detail/order.hpp"
#include "forward.hpp"

#include <concepts>
#include <type_traits>
#include <utility>

namespace kit {

// Tags of the library. Any other type can be a tag, too; `has_tag` asks for it. This is the way to attach rules of your own:
// `template <class T> requires has_tag<T, my_tag> void f(T);`
struct hashable {};     // std::hash, for unordered containers
struct printable {};    // output to streams and with std::format or {fmt}
struct serializable {}; // stored as its value
struct addable {};      // a + b, a - b, -a, +=, -=
struct scalable {};     // a * number, number * a, a / number, *=, /=

/// The base class of a strong type. Creating one from a value is explicit, and the value is only reached through value(). Two different strong
/// types can neither be assigned nor compared. Equality and order exist if T has them.
template <class Self, class T, class... Tags> class strong {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>, "strong: the stored type must be a type of objects without const");
    T value_;

public:
    using stored_type = T;
    template <class Tag> static constexpr bool tagged_with = (std::same_as<Tag, Tags> || ...);

    /// Holds the default value, 0 for numbers.
    constexpr strong() noexcept(std::is_nothrow_default_constructible_v<T>)
        requires std::is_default_constructible_v<T>
        : value_()
    {
    }
    constexpr explicit strong(const T& value) noexcept(std::is_nothrow_copy_constructible_v<T>)
        requires std::is_copy_constructible_v<T>
        : value_(value)
    {
    }
    constexpr explicit strong(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>) : value_(std::move(value)) {}
    /// The value is made in place from these arguments.
    template <class... Arguments>
        requires std::is_constructible_v<T, Arguments...>
    constexpr explicit strong(std::in_place_t, Arguments&&... arguments) : value_(std::forward<Arguments>(arguments)...)
    {
    }

    constexpr T& value() & noexcept { return value_; }
    constexpr const T& value() const& noexcept { return value_; }
    constexpr T&& value() && noexcept { return std::move(value_); }
    constexpr const T&& value() const&& noexcept { return std::move(value_); }

    friend constexpr bool operator==(const Self& a, const Self& b)
        requires detail::has_equal<T, T>
    {
        return static_cast<bool>(a.value() == b.value());
    }
    friend constexpr auto operator<=>(const Self& a, const Self& b)
        requires detail::has_order<T, T>
    {
        return detail::order_of(a.value(), b.value());
    }

    // ---- with the tag addable ----
    friend constexpr Self& operator+=(Self& a, const Self& b)
        requires tagged_with<addable>
    {
        a.value() = static_cast<T>(a.value() + b.value());
        return a;
    }
    friend constexpr Self& operator-=(Self& a, const Self& b)
        requires tagged_with<addable>
    {
        a.value() = static_cast<T>(a.value() - b.value());
        return a;
    }
    friend constexpr Self operator+(const Self& a, const Self& b)
        requires tagged_with<addable>
    {
        return Self(static_cast<T>(a.value() + b.value()));
    }
    friend constexpr Self operator-(const Self& a, const Self& b)
        requires tagged_with<addable>
    {
        return Self(static_cast<T>(a.value() - b.value()));
    }
    friend constexpr Self operator-(const Self& a)
        requires tagged_with<addable>
    {
        return Self(static_cast<T>(-a.value()));
    }

    // ---- with the tag scalable; the result is converted to the stored type, as `static_cast` does it ----
    template <class Number>
        requires(tagged_with<scalable> && std::is_arithmetic_v<Number>)
    friend constexpr Self operator*(const Self& a, Number factor)
    {
        return Self(static_cast<T>(a.value() * factor));
    }
    template <class Number>
        requires(tagged_with<scalable> && std::is_arithmetic_v<Number>)
    friend constexpr Self operator*(Number factor, const Self& a)
    {
        return Self(static_cast<T>(factor * a.value()));
    }
    template <class Number>
        requires(tagged_with<scalable> && std::is_arithmetic_v<Number>)
    friend constexpr Self operator/(const Self& a, Number divisor)
    {
        return Self(static_cast<T>(a.value() / divisor));
    }
    template <class Number>
        requires(tagged_with<scalable> && std::is_arithmetic_v<Number>)
    friend constexpr Self& operator*=(Self& a, Number factor)
    {
        a.value() = static_cast<T>(a.value() * factor);
        return a;
    }
    template <class Number>
        requires(tagged_with<scalable> && std::is_arithmetic_v<Number>)
    friend constexpr Self& operator/=(Self& a, Number divisor)
    {
        a.value() = static_cast<T>(a.value() / divisor);
        return a;
    }
};

namespace detail {
template <class Self, class T, class... Tags> void strong_base(const strong<Self, T, Tags...>*);
}

/// Is T a strong type? Has it this tag?
template <class T>
concept strong_type = std::is_class_v<T> && requires(const T* object) { detail::strong_base(object); };
template <class T, class Tag>
concept has_tag = strong_type<T> && T::template tagged_with<Tag>;

/// The name of a strong type, or of any other type, as the compiler writes it: without and with the namespaces around it.
template <class T> constexpr std::string_view type_name() noexcept { return detail::last_part(detail::long_name<T>()); }
template <class T> constexpr std::string_view full_type_name() noexcept { return detail::long_name<T>(); }

} // namespace kit

#endif
