// tuple<Ts...>: a fixed number of values of any types, side by side.
//
// Where nothing else is said, everything behaves as in std::tuple.
#ifndef KIT_TUPLE_HPP
#define KIT_TUPLE_HPP

#include "detail/invoke.hpp"
#include "forward.hpp"
#include "types.hpp"

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace kit {
namespace detail {

// One element. All elements are direct bases of one class, so nothing is nested, however many there are. Only empty types
// share their place with others: the end of any other type stays free, because functions like std::copy write whole objects.
template <std::size_t Position, class T, bool Empty = std::is_empty_v<T>> struct tuple_element {
    T value;

    constexpr tuple_element() noexcept(std::is_nothrow_default_constructible_v<T>)
        requires std::is_default_constructible_v<T>
        : value()
    {
    }
    template <class U>
    constexpr explicit tuple_element(std::in_place_t, U&& source) noexcept(std::is_nothrow_constructible_v<T, U>) : value(std::forward<U>(source))
    {
    }
};
template <std::size_t Position, class T> struct tuple_element<Position, T, true> {
    [[no_unique_address]] T value;

    constexpr tuple_element() noexcept(std::is_nothrow_default_constructible_v<T>)
        requires std::is_default_constructible_v<T>
        : value()
    {
    }
    template <class U>
    constexpr explicit tuple_element(std::in_place_t, U&& source) noexcept(std::is_nothrow_constructible_v<T, U>) : value(std::forward<U>(source))
    {
    }
};

template <class Positions, class... Ts> struct tuple_elements;
template <std::size_t... Positions, class... Ts>
struct tuple_elements<std::index_sequence<Positions...>, Ts...> : tuple_element<Positions, Ts>... {
    constexpr tuple_elements() = default;
    template <class... Us>
    constexpr explicit tuple_elements(std::in_place_t mark, Us&&... values)
        noexcept(detail::all<std::is_nothrow_constructible_v<Ts, Us>...>)
        : tuple_element<Positions, Ts>(mark, std::forward<Us>(values))...
    {
    }
};

template <std::size_t Position, class T, bool Empty> constexpr T& tuple_value(tuple_element<Position, T, Empty>& element) noexcept
{
    return element.value;
}
template <std::size_t Position, class T, bool Empty> constexpr const T& tuple_value(const tuple_element<Position, T, Empty>& element) noexcept
{
    return element.value;
}

template <class T> inline constexpr bool is_tuple = false;
template <class... Ts> inline constexpr bool is_tuple<tuple<Ts...>> = true;

// Is this the call of a copy or move constructor, or something for the constructor from another tuple?
template <class Tuple, class... Us> inline constexpr bool is_same_tuple = false;
template <class Tuple, class U> inline constexpr bool is_same_tuple<Tuple, U> = std::same_as<std::remove_cvref_t<U>, Tuple>;

} // namespace detail

template <class... Ts> class tuple {
    using positions = std::index_sequence_for<Ts...>;
    static constexpr std::size_t count = sizeof...(Ts);
    static constexpr bool trivially_copied = detail::all<(std::is_trivially_copy_assignable_v<Ts> && !std::is_reference_v<Ts>)...>;
    static constexpr bool trivially_moved = detail::all<(std::is_trivially_move_assignable_v<Ts> && !std::is_reference_v<Ts>)...>;

    detail::tuple_elements<positions, Ts...> all_;

    template <class Other, std::size_t... Positions> constexpr void assign(Other&& other, std::index_sequence<Positions...>)
    {
        detail::run({(static_cast<void>(raw<Positions>() = std::forward<Other>(other).template pass<Positions>()), true)..., true});
    }
    template <class Other, std::size_t... Positions>
    constexpr tuple(std::index_sequence<Positions...>, Other&& other) : all_(std::in_place, std::forward<Other>(other).template pass<Positions>()...)
    {
    }

public:
    using types = type_list<Ts...>;

    /// Every element has its default value, numbers are 0.
    constexpr tuple() = default;

    /// One value for each element. Named objects are copied, temporary and moved ones are moved.
    template <class... Us>
        requires(sizeof...(Us) == count && count > 0 && !detail::is_same_tuple<tuple, Us...> && detail::all<std::is_constructible_v<Ts, Us>...>)
    constexpr explicit(!detail::all<std::is_convertible_v<Us, Ts>...>) tuple(Us&&... values)
        noexcept(detail::all<std::is_nothrow_constructible_v<Ts, Us>...>)
        : all_(std::in_place, std::forward<Us>(values)...)
    {
    }

    /// From a tuple with other types.
    template <class... Us>
        requires(sizeof...(Us) == count && count > 0 && !std::same_as<tuple, tuple<Us...>> && detail::all<std::is_constructible_v<Ts, const Us&>...> &&
                 !(count == 1 && detail::all<std::is_constructible_v<Ts, const tuple<Us...>&>...>))
    constexpr explicit(!detail::all<std::is_convertible_v<const Us&, Ts>...>) tuple(const tuple<Us...>& other) : tuple(positions{}, other)
    {
    }
    template <class... Us>
        requires(sizeof...(Us) == count && count > 0 && !std::same_as<tuple, tuple<Us...>> && detail::all<std::is_constructible_v<Ts, Us>...> &&
                 !(count == 1 && detail::all<std::is_constructible_v<Ts, tuple<Us...>>...>))
    constexpr explicit(!detail::all<std::is_convertible_v<Us, Ts>...>) tuple(tuple<Us...>&& other) : tuple(positions{}, std::move(other))
    {
    }

    constexpr tuple(const tuple&) = default;
    constexpr tuple(tuple&&) = default;
    constexpr ~tuple() = default;

    /// Assigns element by element. For references this changes the objects that they refer to.
    constexpr tuple& operator=(const tuple&)
        requires trivially_copied
    = default;
    constexpr tuple& operator=(const tuple& other) noexcept(detail::all<std::is_nothrow_copy_assignable_v<Ts>...>)
        requires(!trivially_copied && detail::all<std::is_copy_assignable_v<Ts>...>)
    {
        assign(other, positions{});
        return *this;
    }
    constexpr tuple& operator=(tuple&&)
        requires trivially_moved
    = default;
    constexpr tuple& operator=(tuple&& other) noexcept(detail::all<std::is_nothrow_move_assignable_v<Ts>...>)
        requires(!trivially_moved && detail::all<std::is_move_assignable_v<Ts>...>)
    {
        assign(std::move(other), positions{});
        return *this;
    }
    template <class... Us>
        requires(sizeof...(Us) == count && !std::same_as<tuple, tuple<Us...>> && detail::all<std::is_assignable_v<Ts&, const Us&>...>)
    constexpr tuple& operator=(const tuple<Us...>& other)
    {
        assign(other, positions{});
        return *this;
    }
    template <class... Us>
        requires(sizeof...(Us) == count && !std::same_as<tuple, tuple<Us...>> && detail::all<std::is_assignable_v<Ts&, Us>...>)
    constexpr tuple& operator=(tuple<Us...>&& other)
    {
        assign(std::move(other), positions{});
        return *this;
    }

    // The element at a position; for the library, `get` is for everybody. pass() gives references as std::forward does.
    template <std::size_t Position> constexpr auto& raw() noexcept { return detail::tuple_value<Position>(all_); }
    template <std::size_t Position> constexpr auto& raw() const noexcept { return detail::tuple_value<Position>(all_); }
    template <std::size_t Position> constexpr auto pass() const& noexcept -> const type_at<Position, types>& { return raw<Position>(); }
    template <std::size_t Position> constexpr auto pass() & noexcept -> const type_at<Position, types>& { return raw<Position>(); }
    template <std::size_t Position> constexpr auto pass() && noexcept -> type_at<Position, types>&&
    {
        return static_cast<type_at<Position, types>&&>(raw<Position>());
    }

    friend constexpr void swap(tuple& a, tuple& b) noexcept(detail::all<std::is_nothrow_swappable_v<Ts>...>)
        requires(detail::all<std::is_swappable_v<Ts>...>)
    {
        [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
            using std::swap;
            detail::run({(static_cast<void>(swap(a.template raw<Positions>(), b.template raw<Positions>())), true)..., true});
        }(positions{});
    }
};

template <class... Us> tuple(Us...) -> tuple<Us...>;

/// The element at this position, or the one of this type, which must occur once. From a temporary tuple it can be moved away.
template <std::size_t Position, class... Ts> constexpr auto get(tuple<Ts...>& value) noexcept -> type_at<Position, type_list<Ts...>>&
{
    return value.template raw<Position>();
}
template <std::size_t Position, class... Ts> constexpr auto get(const tuple<Ts...>& value) noexcept -> const type_at<Position, type_list<Ts...>>&
{
    return value.template raw<Position>();
}
template <std::size_t Position, class... Ts> constexpr auto get(tuple<Ts...>&& value) noexcept -> type_at<Position, type_list<Ts...>>&&
{
    return std::move(value).template pass<Position>();
}
template <std::size_t Position, class... Ts> constexpr auto get(const tuple<Ts...>&& value) noexcept -> const type_at<Position, type_list<Ts...>>&&
{
    return static_cast<const type_at<Position, type_list<Ts...>>&&>(value.template raw<Position>());
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr T& get(tuple<Ts...>& value) noexcept
{
    return kit::get<position_of<T>(type_list<Ts...>{})>(value);
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr const T& get(const tuple<Ts...>& value) noexcept
{
    return kit::get<position_of<T>(type_list<Ts...>{})>(value);
}
template <class T, class... Ts>
    requires(times_in<T>(type_list<Ts...>{}) == 1)
constexpr T&& get(tuple<Ts...>&& value) noexcept
{
    return kit::get<position_of<T>(type_list<Ts...>{})>(std::move(value));
}

/// A tuple of references to these objects: `tie(a, b) = make();`
template <class... Ts> constexpr tuple<Ts&...> tie(Ts&... objects) noexcept { return tuple<Ts&...>(objects...); }

/// `function(element 0, element 1, ...)`
template <class Function, class Tuple>
    requires detail::is_tuple<std::remove_cvref_t<Tuple>>
constexpr decltype(auto) apply(Function&& function, Tuple&& values)
{
    return [&]<std::size_t... Positions>(std::index_sequence<Positions...>) -> decltype(auto) {
        return detail::invoke(std::forward<Function>(function), kit::get<Positions>(std::forward<Tuple>(values))...);
    }(std::make_index_sequence<count_of(typename std::remove_cvref_t<Tuple>::types{})>{});
}

/// Calls `action(element)` for each element, in their order.
template <class Tuple, class Action>
    requires detail::is_tuple<std::remove_cvref_t<Tuple>>
constexpr void for_each(Tuple&& values, Action&& action)
{
    [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
        detail::run({(static_cast<void>(detail::invoke(action, kit::get<Positions>(std::forward<Tuple>(values)))), true)..., true});
    }(std::make_index_sequence<count_of(typename std::remove_cvref_t<Tuple>::types{})>{});
}

/// Calls `action(position, element)` for each element. The position is a position_constant, so it can be used as a template argument.
template <class Tuple, class Action>
    requires detail::is_tuple<std::remove_cvref_t<Tuple>>
constexpr void for_each_with_position(Tuple&& values, Action&& action)
{
    [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
        detail::run({(static_cast<void>(detail::invoke(action, position_constant<Positions>{}, kit::get<Positions>(std::forward<Tuple>(values)))), true)..., true});
    }(std::make_index_sequence<count_of(typename std::remove_cvref_t<Tuple>::types{})>{});
}

} // namespace kit

// For structured bindings: auto [a, b] = tuple(1, 'y');
template <class... Ts> struct std::tuple_size<kit::tuple<Ts...>> : std::integral_constant<std::size_t, sizeof...(Ts)> {};
template <std::size_t Position, class... Ts> struct std::tuple_element<Position, kit::tuple<Ts...>> {
    using type = kit::type_at<Position, kit::type_list<Ts...>>;
};

#endif
