// variant<Ts...>: exactly one value, of one of these types.
//
// Where nothing else is said, everything behaves as in std::variant.
#ifndef KIT_VARIANT_HPP
#define KIT_VARIANT_HPP

#include "check.hpp"
#include "detail/invoke.hpp"
#include "forward.hpp"
#include "types.hpp"

#include <concepts>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

namespace kit {

/// Thrown when a variant does not hold what is asked for, or holds nothing after a failed change.
class wrong_alternative : public std::exception {
    const char* text_;

public:
    explicit wrong_alternative(const char* text) noexcept : text_(text) {}
    const char* what() const noexcept override { return text_; }
};

namespace detail {

// The alternatives form a balanced tree of unions, so the depth grows only with the logarithm of their number.
template <class List, std::size_t First, std::size_t Count, bool Trivial> union variant_node {
    static constexpr std::size_t middle = First + Count / 2;
    char nothing;
    variant_node<List, First, Count / 2, Trivial> left;
    variant_node<List, middle, Count - Count / 2, Trivial> right;

    constexpr variant_node() noexcept : nothing(0) {}
    template <std::size_t Position, class... Arguments>
        requires(Position < middle)
    constexpr explicit variant_node(position_constant<Position> position, Arguments&&... arguments)
        : left(position, std::forward<Arguments>(arguments)...)
    {
    }
    template <std::size_t Position, class... Arguments>
        requires(Position >= middle)
    constexpr explicit variant_node(position_constant<Position> position, Arguments&&... arguments)
        : right(position, std::forward<Arguments>(arguments)...)
    {
    }
    constexpr variant_node(const variant_node&) = default;
    constexpr variant_node& operator=(const variant_node&) = default;
    constexpr ~variant_node()
        requires Trivial
    = default;
    constexpr ~variant_node() {}
};

template <class List, std::size_t First, bool Trivial> union variant_node<List, First, 1, Trivial> {
    char nothing;
    std::remove_const_t<type_at<First, List>> value;

    constexpr variant_node() noexcept : nothing(0) {}
    template <class... Arguments>
    constexpr explicit variant_node(position_constant<First>, Arguments&&... arguments) : value(std::forward<Arguments>(arguments)...)
    {
    }
    constexpr variant_node(const variant_node&) = default;
    constexpr variant_node& operator=(const variant_node&) = default;
    constexpr ~variant_node()
        requires Trivial
    = default;
    constexpr ~variant_node() {}
};

template <std::size_t Position, class List, std::size_t First, std::size_t Count, bool Trivial>
constexpr auto& variant_value(variant_node<List, First, Count, Trivial>& node) noexcept
{
    if constexpr (Count == 1)
        return node.value;
    else if constexpr (Position < First + Count / 2)
        return detail::variant_value<Position>(node.left);
    else
        return detail::variant_value<Position>(node.right);
}
template <std::size_t Position, class List, std::size_t First, std::size_t Count, bool Trivial>
constexpr const auto& variant_value(const variant_node<List, First, Count, Trivial>& node) noexcept
{
    if constexpr (Count == 1)
        return node.value;
    else if constexpr (Position < First + Count / 2)
        return detail::variant_value<Position>(node.left);
    else
        return detail::variant_value<Position>(node.right);
}

// One number is kept for "no value".
template <std::size_t Count>
using variant_index = std::conditional_t<Count < 0xff, std::uint8_t, std::conditional_t<Count < 0xffff, std::uint16_t, std::uint32_t>>;

// Which alternative takes a value of the type U? The one of the same type, or the one that overload resolution chooses
// among those that take it without losing anything.
template <std::size_t Position, class T> struct variant_candidate {
    template <class U>
        requires requires { std::type_identity_t<T[]>{std::declval<U>()}; }
    static position_constant<Position> choose(T, U&&);
};
template <class Positions, class... Ts> struct variant_candidates;
template <std::size_t... Positions, class... Ts>
struct variant_candidates<std::index_sequence<Positions...>, Ts...> : variant_candidate<Positions, Ts>... {
    using variant_candidate<Positions, Ts>::choose...;
};

template <class U, class... Ts> constexpr std::size_t choose_alternative()
{
    using list = type_list<std::remove_cv_t<Ts>...>;
    using plain = std::remove_cvref_t<U>;
    constexpr std::size_t times = kit::times_in<plain>(list{});
    if constexpr (times == 1) {
        return kit::position_of<plain>(list{});
    } else if constexpr (times > 1) {
        return not_found;
    } else {
        using candidates = variant_candidates<std::index_sequence_for<Ts...>, Ts...>;
        if constexpr (requires { candidates::choose(std::declval<U>(), std::declval<U>()); })
            return decltype(candidates::choose(std::declval<U>(), std::declval<U>()))::value;
        else
            return not_found;
    }
}

template <class T> inline constexpr bool is_variant = false;
template <class... Ts> inline constexpr bool is_variant<variant<Ts...>> = true;
template <class T> inline constexpr bool is_in_place = false;
template <> inline constexpr bool is_in_place<std::in_place_t> = true;
template <class T> inline constexpr bool is_in_place<std::in_place_type_t<T>> = true;
template <std::size_t Position> inline constexpr bool is_in_place<std::in_place_index_t<Position>> = true;

template <class U, class... Ts> constexpr bool can_choose()
{
    if constexpr (is_variant<std::remove_cvref_t<U>> || is_in_place<std::remove_cvref_t<U>>) {
        return false;
    } else {
        constexpr std::size_t position = choose_alternative<U, Ts...>();
        if constexpr (position == not_found)
            return false;
        else
            return std::is_constructible_v<type_at<position, type_list<Ts...>>, U>;
    }
}

template <class Function, class Alternative> struct function_for_alternative {
    static_assert(std::is_invocable_v<Function, Alternative>,
                  "visiting: no function takes this alternative, see function_for_alternative<Function, Alternative>");
    static constexpr bool found = std::is_invocable_v<Function, Alternative>;
};

// Function addresses cannot be base classes, so they get a wrapper.
template <class Function> struct as_base {
    using type = Function;
};
template <class Result, class... Arguments> struct as_base<Result (*)(Arguments...)> {
    struct type {
        Result (*function)(Arguments...);
        constexpr Result operator()(Arguments... arguments) const { return function(std::forward<Arguments>(arguments)...); }
    };
};

} // namespace detail

/// Several functions as one object with overloaded calls.
template <class... Functions> struct overloaded : Functions... {
    using Functions::operator()...;
};
template <class... Functions> constexpr auto overload(Functions&&... functions)
{
    return overloaded<typename detail::as_base<std::decay_t<Functions>>::type...>{{std::forward<Functions>(functions)}...};
}

template <class... Ts> class variant {
    static_assert(sizeof...(Ts) > 0, "variant: at least one alternative is necessary");
    static_assert(detail::all<(std::is_object_v<Ts> && !std::is_array_v<Ts> && std::is_destructible_v<Ts>)...>, "variant: every alternative must be a type of objects");

    using list = type_list<Ts...>;
    static constexpr std::size_t count = sizeof...(Ts);
    static constexpr bool trivial_end = detail::all<std::is_trivially_destructible_v<Ts>...>;
    static constexpr bool copy_made = detail::all<std::is_copy_constructible_v<Ts>...>;
    static constexpr bool move_made = detail::all<std::is_move_constructible_v<Ts>...>;
    static constexpr bool copy_assigned = copy_made && detail::all<std::is_copy_assignable_v<Ts>...>;
    static constexpr bool move_assigned = move_made && detail::all<std::is_move_assignable_v<Ts>...>;
    static constexpr bool trivial_copy_made = detail::all<std::is_trivially_copy_constructible_v<Ts>...>;
    static constexpr bool trivial_move_made = trivial_copy_made && detail::all<std::is_trivially_move_constructible_v<Ts>...>;
    static constexpr bool trivial_copy_assigned = trivial_copy_made && trivial_end && detail::all<std::is_trivially_copy_assignable_v<Ts>...>;
    static constexpr bool trivial_move_assigned = trivial_copy_assigned && trivial_move_made && detail::all<std::is_trivially_move_assignable_v<Ts>...>;

    using index_type = detail::variant_index<count>;
    static constexpr index_type no_index = static_cast<index_type>(-1);

    detail::variant_node<list, 0, count, trivial_end> root_;
    index_type index_;

    template <std::size_t Position, class... Arguments> constexpr auto& construct(Arguments&&... arguments)
    {
        std::construct_at(std::addressof(root_), position_constant<Position>{}, std::forward<Arguments>(arguments)...);
        index_ = static_cast<index_type>(Position);
        return raw<Position>();
    }
    constexpr void destroy() noexcept
    {
        if (index_ == no_index)
            return;
        if constexpr (!trivial_end)
            detail::with_position<0, count>(index_, [this](auto position) { std::destroy_at(std::addressof(this->template raw<position>())); });
        std::construct_at(std::addressof(root_));
        index_ = no_index;
    }
    constexpr void copy_from(const variant& other)
    {
        if (other.index_ != no_index)
            detail::with_position<0, count>(other.index_, [&](auto position) { construct<position>(other.template raw<position>()); });
    }
    constexpr void move_from(variant& other)
    {
        if (other.index_ != no_index)
            detail::with_position<0, count>(other.index_, [&](auto position) { construct<position>(std::move(other.template raw<position>())); });
    }

public:
    using alternatives = list;

    /// Holds a default value of the first alternative. Does not exist if that type has none.
    constexpr variant() noexcept(std::is_nothrow_default_constructible_v<type_at<0, list>>)
        requires std::is_default_constructible_v<type_at<0, list>>
        : root_(position_constant<0>{}), index_(0)
    {
    }

    /// From a value. The alternative of exactly this type takes it, if there is only one. Otherwise overload resolution
    /// chooses among the alternatives that take it without narrowing. If the choice is not clear, this is a compile error.
    template <class U>
        requires(detail::can_choose<U, Ts...>())
    constexpr variant(U&& value) : variant(std::in_place_index<detail::choose_alternative<U, Ts...>()>, std::forward<U>(value))
    {
    }
    /// The alternative at this position, made in place from the arguments.
    template <std::size_t Position, class... Arguments>
        requires(Position < count && std::is_constructible_v<type_at<Position, list>, Arguments...>)
    constexpr explicit variant(std::in_place_index_t<Position>, Arguments&&... arguments)
        : root_(position_constant<Position>{}, std::forward<Arguments>(arguments)...), index_(static_cast<index_type>(Position))
    {
    }
    /// The alternative of this type, which must occur once.
    template <class T, class... Arguments>
        requires(kit::times_in<T>(list{}) == 1 && std::is_constructible_v<T, Arguments...>)
    constexpr explicit variant(std::in_place_type_t<T>, Arguments&&... arguments)
        : variant(std::in_place_index<kit::position_of<T>(list{})>, std::forward<Arguments>(arguments)...)
    {
    }

    constexpr variant(const variant&)
        requires trivial_copy_made
    = default;
    constexpr variant(const variant& other) noexcept(detail::all<std::is_nothrow_copy_constructible_v<Ts>...>)
        requires(copy_made && !trivial_copy_made)
        : index_(no_index)
    {
        copy_from(other);
    }
    constexpr variant(variant&&)
        requires trivial_move_made
    = default;
    constexpr variant(variant&& other) noexcept(detail::all<std::is_nothrow_move_constructible_v<Ts>...>)
        requires(move_made && !trivial_move_made)
        : index_(no_index)
    {
        move_from(other);
    }

    constexpr ~variant()
        requires trivial_end
    = default;
    constexpr ~variant() { destroy(); }

    constexpr variant& operator=(const variant&)
        requires trivial_copy_assigned
    = default;
    /// The same alternative is assigned. For another one the new value is complete before the old one ends, so the other variant may belong to
    /// something that this one owns, and a copy that fails changes nothing. If moving the new value to its place fails, there is no value.
    constexpr variant& operator=(const variant& other)
        noexcept(detail::all<std::is_nothrow_copy_constructible_v<Ts>...> && detail::all<std::is_nothrow_copy_assignable_v<Ts>...>)
        requires(copy_assigned && !trivial_copy_assigned)
    {
        if (this == std::addressof(other))
            return *this;
        if (other.index_ == no_index) {
            destroy();
            return *this;
        }
        detail::with_position<0, count>(other.index_, [&](auto position) {
            using type = type_at<position, list>;
            const auto& value = other.template raw<position>();
            if (index_ == other.index_) {
                raw<position>() = value;
            } else if constexpr ((trivial_end && std::is_nothrow_copy_constructible_v<type>) || !move_made) {
                destroy();
                construct<position>(value);
            } else {
                type copy(value);
                destroy();
                construct<position>(std::move(copy));
            }
        });
        return *this;
    }
    constexpr variant& operator=(variant&&)
        requires trivial_move_assigned
    = default;
    constexpr variant& operator=(variant&& other)
        noexcept(detail::all<std::is_nothrow_move_constructible_v<Ts>...> && detail::all<std::is_nothrow_move_assignable_v<Ts>...>)
        requires(move_assigned && !trivial_move_assigned)
    {
        if (this == std::addressof(other))
            return *this;
        if (other.index_ == no_index) {
            destroy();
            return *this;
        }
        detail::with_position<0, count>(other.index_, [&](auto position) {
            using type = type_at<position, list>;
            auto& value = other.template raw<position>();
            if (index_ == other.index_) {
                raw<position>() = std::move(value);
            } else if constexpr (trivial_end && std::is_nothrow_move_constructible_v<type>) {
                destroy();
                construct<position>(std::move(value));
            } else {
                type moved(std::move(value));
                destroy();
                construct<position>(std::move(moved));
            }
        });
        return *this;
    }
    /// Assigns a value. Which alternative takes it is decided as in the constructor.
    template <class U>
        requires(detail::can_choose<U, Ts...>())
    constexpr variant& operator=(U&& value)
    {
        constexpr std::size_t position = detail::choose_alternative<U, Ts...>();
        using type = type_at<position, list>;
        if constexpr (std::is_assignable_v<type&, U>) {
            if (index_ == position) {
                raw<position>() = std::forward<U>(value);
                return *this;
            }
        }
        // The new value is complete before the old one ends, because `value` may be a part of the old one.
        if constexpr (std::is_move_constructible_v<type>) {
            type made(std::forward<U>(value));
            emplace<position>(std::move(made));
        } else {
            emplace<position>(std::forward<U>(value));
        }
        return *this;
    }

    /// Ends the old value and makes a new one in place. If that throws, the variant has no value.
    template <std::size_t Position, class... Arguments>
        requires(Position < count && std::is_constructible_v<type_at<Position, list>, Arguments...>)
    constexpr type_at<Position, list>& emplace(Arguments&&... arguments)
    {
        destroy();
        return construct<Position>(std::forward<Arguments>(arguments)...);
    }
    template <class T, class... Arguments>
        requires(kit::times_in<T>(list{}) == 1 && std::is_constructible_v<T, Arguments...>)
    constexpr T& emplace(Arguments&&... arguments)
    {
        return emplace<kit::position_of<T>(list{})>(std::forward<Arguments>(arguments)...);
    }

    /// The position of the alternative that is held, or `not_found`.
    constexpr std::size_t position() const noexcept { return index_ == no_index ? not_found : index_; }
    /// Is there no value? This only happens after a change that has thrown an exception.
    constexpr bool is_valueless() const noexcept { return index_ == no_index; }

    /// Calls the function for the value that is held, see the free function `visit`. With several functions the one that fits is
    /// called; an alternative that no function takes is a compile error.
    template <class... Functions> constexpr decltype(auto) visit(Functions&&... functions) &;
    template <class... Functions> constexpr decltype(auto) visit(Functions&&... functions) const&;
    template <class... Functions> constexpr decltype(auto) visit(Functions&&... functions) &&;

    /// The alternative at this position without a check. For the library; `get` and `get_if` are for everybody.
    template <std::size_t Position> constexpr type_at<Position, list>& raw() noexcept { return detail::variant_value<Position>(root_); }
    template <std::size_t Position> constexpr const type_at<Position, list>& raw() const noexcept { return detail::variant_value<Position>(root_); }

    friend constexpr void swap(variant& a, variant& b) noexcept(noexcept(variant(std::move(a))) && noexcept(a = std::move(b)))
        requires(move_made && move_assigned)
    {
        if (std::addressof(a) == std::addressof(b))
            return;
        variant kept(std::move(a));
        a = std::move(b);
        b = std::move(kept);
    }
};

// ---- access ----

/// Does the variant hold the alternative T, which must occur once?
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr bool holds(const variant<Ts...>& value) noexcept
{
    return value.position() == position_of<T>(type_list<Ts...>{});
}

/// The address of the alternative, or nullptr if the variant holds another one.
template <std::size_t Position, class... Ts> constexpr type_at<Position, type_list<Ts...>>* get_if(variant<Ts...>& value) noexcept
{
    return value.position() == Position ? std::addressof(value.template raw<Position>()) : nullptr;
}
template <std::size_t Position, class... Ts> constexpr const type_at<Position, type_list<Ts...>>* get_if(const variant<Ts...>& value) noexcept
{
    return value.position() == Position ? std::addressof(value.template raw<Position>()) : nullptr;
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr T* get_if(variant<Ts...>& value) noexcept
{
    return kit::get_if<position_of<T>(type_list<Ts...>{})>(value);
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr const T* get_if(const variant<Ts...>& value) noexcept
{
    return kit::get_if<position_of<T>(type_list<Ts...>{})>(value);
}
template <class Wanted, class... Ts> void get_if(const variant<Ts...>&&) = delete;
template <std::size_t Position, class... Ts> void get_if(const variant<Ts...>&&) = delete;

/// The alternative at this position. Throws wrong_alternative if the variant holds another one.
template <std::size_t Position, class... Ts> constexpr auto& get(variant<Ts...>& value)
{
    if (value.position() != Position)
        throw wrong_alternative("kit: the variant holds another alternative");
    return value.template raw<Position>();
}
template <std::size_t Position, class... Ts> constexpr const auto& get(const variant<Ts...>& value)
{
    if (value.position() != Position)
        throw wrong_alternative("kit: the variant holds another alternative");
    return value.template raw<Position>();
}
template <std::size_t Position, class... Ts> constexpr auto&& get(variant<Ts...>&& value) { return std::move(kit::get<Position>(value)); }
/// The alternative of this type, which must occur once.
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr T& get(variant<Ts...>& value)
{
    return kit::get<position_of<T>(type_list<Ts...>{})>(value);
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr const T& get(const variant<Ts...>& value)
{
    return kit::get<position_of<T>(type_list<Ts...>{})>(value);
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr T&& get(variant<Ts...>&& value)
{
    return std::move(kit::get<position_of<T>(type_list<Ts...>{})>(value));
}

// ---- visiting ----

namespace detail {

// The alternative as the visitor gets it: movable if the variant is a temporary object, constant if it is constant.
template <class T, class Variant> using constant_like = std::conditional_t<std::is_const_v<std::remove_reference_t<Variant>>, const T, T>;
template <class T, class Variant>
using category_like = std::conditional_t<std::is_lvalue_reference_v<Variant>, constant_like<T, Variant>&, constant_like<T, Variant>&&>;
template <std::size_t Position, class Variant>
using forwarded_alternative = category_like<type_at<Position, typename std::remove_cvref_t<Variant>::alternatives>, Variant&&>;
template <std::size_t Position, class Variant> constexpr forwarded_alternative<Position, Variant> forward_alternative(Variant&& value) noexcept
{
    return static_cast<forwarded_alternative<Position, Variant>>(value.template raw<Position>());
}

template <class Function, class Variant, std::size_t... Positions>
constexpr bool every_alternative_has_a_function(std::index_sequence<Positions...>)
{
    return detail::all<function_for_alternative<Function, forwarded_alternative<Positions, Variant>>::found...>;
}
template <class Function, class Variant, std::size_t... Positions> constexpr bool all_results_are_equal(std::index_sequence<Positions...>)
{
    using first = std::invoke_result_t<Function, forwarded_alternative<0, Variant>>;
    return detail::all<std::is_same_v<first, std::invoke_result_t<Function, forwarded_alternative<Positions, Variant>>>...>;
}

template <class Variant> inline constexpr std::size_t alternatives_of = kit::count_of(typename std::remove_cvref_t<Variant>::alternatives{});

template <class Function, class Variant> constexpr decltype(auto) visit_one(Function&& function, Variant&& value)
{
    using positions = std::make_index_sequence<alternatives_of<Variant>>;
    if constexpr (detail::every_alternative_has_a_function<Function, Variant>(positions{})) {
        static_assert(detail::all_results_are_equal<Function, Variant>(positions{}), "visiting: the functions must have results of the same type");
        if (value.is_valueless())
            throw wrong_alternative("kit: the variant has no value");
        return detail::with_position<0, alternatives_of<Variant>>(value.position(), [&](auto position) -> decltype(auto) {
            return detail::invoke(std::forward<Function>(function), detail::forward_alternative<position>(std::forward<Variant>(value)));
        });
    }
}

} // namespace detail

/// Calls `function(alternative)` with the alternative that the variant holds, and returns the result. It must have the same type
/// for all alternatives. Throws wrong_alternative if the variant has no value. The time does not depend on the
/// alternative more than the logarithm of their number.
template <class Function, class Variant>
    requires detail::is_variant<std::remove_cvref_t<Variant>>
constexpr decltype(auto) visit(Function&& function, Variant&& value)
{
    return detail::visit_one(std::forward<Function>(function), std::forward<Variant>(value));
}
/// The same for several variants: `function(alternative of the first, alternative of the second, ...)`.
template <class Function, class First, class Second, class... More>
    requires(detail::is_variant<std::remove_cvref_t<First>> && detail::is_variant<std::remove_cvref_t<Second>> &&
             detail::all<detail::is_variant<std::remove_cvref_t<More>>...>)
constexpr decltype(auto) visit(Function&& function, First&& first, Second&& second, More&&... more)
{
    return detail::visit_one(
        [&](auto&& alternative) -> decltype(auto) {
            return kit::visit(
                [&](auto&&... others) -> decltype(auto) {
                    return detail::invoke(std::forward<Function>(function), std::forward<decltype(alternative)>(alternative),
                                       std::forward<decltype(others)>(others)...);
                },
                std::forward<Second>(second), std::forward<More>(more)...);
        },
        std::forward<First>(first));
}

template <class... Ts> template <class... Functions> constexpr decltype(auto) variant<Ts...>::visit(Functions&&... functions) &
{
    return kit::visit(kit::overload(std::forward<Functions>(functions)...), *this);
}
template <class... Ts> template <class... Functions> constexpr decltype(auto) variant<Ts...>::visit(Functions&&... functions) const&
{
    return kit::visit(kit::overload(std::forward<Functions>(functions)...), *this);
}
template <class... Ts> template <class... Functions> constexpr decltype(auto) variant<Ts...>::visit(Functions&&... functions) &&
{
    return kit::visit(kit::overload(std::forward<Functions>(functions)...), std::move(*this));
}

} // namespace kit

#endif
