// Lists of types and lists of numbers. They have no members and are cheap to pass to functions.
#ifndef KIT_TYPES_HPP
#define KIT_TYPES_HPP

#include "forward.hpp"

#include <cstddef>
#include <initializer_list>
#include <type_traits>
#include <utility>

namespace kit {

/// A list of types. Used as a value, it selects an overload: `f(type_list<int, char>{})`.
template <class... Ts> struct type_list {
    friend constexpr bool operator==(type_list, type_list) noexcept { return true; }
};

/// A list of numbers of the type T.
template <class T, T... Values> struct number_list {
    friend constexpr bool operator==(number_list, number_list) noexcept { return true; }
};

/// Carries a type without making an object of it.
template <class T> struct type_box {
    using type = T;
};

/// A position as a type, for functions that need it as a constant.
template <std::size_t Position> using position_constant = std::integral_constant<std::size_t, Position>;

/// Stands for "not in the list".
inline constexpr std::size_t not_found = static_cast<std::size_t>(-1);

namespace detail {

template <std::size_t Position, class T> struct numbered_type {};

template <class Positions, class... Ts> struct numbered_types;
template <std::size_t... Positions, class... Ts>
struct numbered_types<std::index_sequence<Positions...>, Ts...> : numbered_type<Positions, Ts>... {};

// The compiler finds the one base class that fits. So a whole list costs one class, not one for each position.
template <std::size_t Position, class T> type_box<T> select_type(const numbered_type<Position, T>*);

template <std::size_t Position, std::size_t Count> struct position_check {
    static_assert(Position < Count, "the position is outside of the list: see position_check<Position, Count>");
    static constexpr bool good = Position < Count;
};

template <std::size_t Position, class... Ts> constexpr auto find_type()
{
    if constexpr (position_check<Position, sizeof...(Ts)>::good)
        return decltype(select_type<Position>(
            static_cast<const numbered_types<std::index_sequence_for<Ts...>, Ts...>*>(nullptr))){};
    else
        return type_box<void>{};
}

template <std::size_t Position, class List> struct found_type;
template <std::size_t Position, class... Ts> struct found_type<Position, type_list<Ts...>> {
#if defined(__has_builtin)
#if __has_builtin(__type_pack_element)
#define KIT_HAS_TYPE_PACK_ELEMENT 1
#endif
#endif
#ifdef KIT_HAS_TYPE_PACK_ELEMENT
    static constexpr auto find()
    {
        if constexpr (position_check<Position, sizeof...(Ts)>::good)
            return type_box<__type_pack_element<Position, Ts...>>{};
        else
            return type_box<void>{};
    }
    using type = typename decltype(find())::type;
#undef KIT_HAS_TYPE_PACK_ELEMENT
#else
    using type = typename decltype(find_type<Position, Ts...>())::type;
#endif
};

// Folds like (Values && ...) and (f(Values), ...), but without a limit: Clang allows 256 entries in a fold.
template <bool...> struct flags;
template <bool... Values> inline constexpr bool all = std::is_same_v<flags<Values..., true>, flags<true, Values...>>;
template <std::size_t Count> constexpr void run(const bool (&&)[Count]) noexcept {}

template <class T, T... Values> struct number_storage {
    T item[sizeof...(Values) ? sizeof...(Values) : 1] = {Values...};
};

} // namespace detail

// ---- questions, for both kinds of lists ----

/// The number of entries.
template <class... Ts> constexpr std::size_t count_of(type_list<Ts...>) noexcept { return sizeof...(Ts); }
template <class T, T... Values> constexpr std::size_t count_of(number_list<T, Values...>) noexcept { return sizeof...(Values); }

/// Is there no entry?
template <class... Ts> constexpr bool is_empty(type_list<Ts...>) noexcept { return sizeof...(Ts) == 0; }
template <class T, T... Values> constexpr bool is_empty(number_list<T, Values...>) noexcept { return sizeof...(Values) == 0; }

/// The position of the first entry that is exactly this type, or `not_found`.
template <class Wanted, class... Ts> constexpr std::size_t position_of(type_list<Ts...>) noexcept
{
    constexpr bool same[] = {std::is_same_v<Wanted, Ts>..., false};
    for (std::size_t i = 0; i < sizeof...(Ts); ++i)
        if (same[i])
            return i;
    return not_found;
}
/// The position of the first entry with this value, or `not_found`.
template <class T, T... Values> constexpr std::size_t position_of(number_list<T, Values...>, std::type_identity_t<T> wanted) noexcept
{
    constexpr detail::number_storage<T, Values...> all;
    for (std::size_t i = 0; i < sizeof...(Values); ++i)
        if (all.item[i] == wanted)
            return i;
    return not_found;
}

/// Is the type, or the number, in the list?
template <class Wanted, class... Ts> constexpr bool contains(type_list<Ts...> list) noexcept { return position_of<Wanted>(list) != not_found; }
template <class T, T... Values> constexpr bool contains(number_list<T, Values...> list, std::type_identity_t<T> wanted) noexcept
{
    return position_of(list, wanted) != not_found;
}

/// How often is the type in the list?
template <class Wanted, class... Ts> constexpr std::size_t times_in(type_list<Ts...>) noexcept
{
    std::size_t times = 0;
    for (bool same : {std::is_same_v<Wanted, Ts>..., false})
        times += same;
    return times;
}

// ---- parts ----

/// The type at a position, exactly as it is in the list. A position outside of the list is a compile error.
template <std::size_t Position, class List> using type_at = typename detail::found_type<Position, List>::type;

template <class List> using first_type = type_at<0, List>;
template <class... Ts> constexpr auto last_of(type_list<Ts...>) noexcept { return type_box<type_at<sizeof...(Ts) - 1, type_list<Ts...>>>{}; }
template <class List> using last_type = typename decltype(last_of(List{}))::type;

/// The number at a position. A position outside of the list is a compile error.
template <std::size_t Position, class T, T... Values> constexpr T number_at(number_list<T, Values...>) noexcept
{
    if constexpr (detail::position_check<Position, sizeof...(Values)>::good)
        return detail::number_storage<T, Values...>{}.item[Position];
    else
        return T{};
}
template <class T, T... Values> constexpr T first_number(number_list<T, Values...> list) noexcept { return number_at<0>(list); }
template <class T, T... Values> constexpr T last_number(number_list<T, Values...> list) noexcept { return number_at<sizeof...(Values) - 1>(list); }

/// All entries but the first. The list must not be empty.
template <class First, class... Rest> constexpr type_list<Rest...> without_first(type_list<First, Rest...>) noexcept { return {}; }
template <class T, T First, T... Rest> constexpr number_list<T, Rest...> without_first(number_list<T, First, Rest...>) noexcept { return {}; }

// ---- joining and changing ----

/// One list with the entries of all lists, in this order. Without a list the result is an empty list of types.
constexpr type_list<> joined() noexcept { return {}; }
template <class... Ts> constexpr type_list<Ts...> joined(type_list<Ts...>) noexcept { return {}; }
template <class... As, class... Bs, class... Rest> constexpr auto joined(type_list<As...>, type_list<Bs...>, Rest... rest) noexcept
{
    return joined(type_list<As..., Bs...>{}, rest...);
}
template <class T, T... Values> constexpr number_list<T, Values...> joined(number_list<T, Values...>) noexcept { return {}; }
template <class T, T... As, T... Bs, class... Rest>
constexpr auto joined(number_list<T, As...>, number_list<T, Bs...>, Rest... rest) noexcept
{
    return joined(number_list<T, As..., Bs...>{}, rest...);
}

namespace detail {

template <class List, template <class...> class Target> struct transfer_types;
template <class... Ts, template <class...> class Target> struct transfer_types<type_list<Ts...>, Target> {
    using type = Target<Ts...>;
};
template <class List, template <auto...> class Target> struct transfer_numbers;
template <class T, T... Values, template <auto...> class Target> struct transfer_numbers<number_list<T, Values...>, Target> {
    using type = Target<Values...>;
};
template <class T> struct list_of_parameters;
template <template <class...> class Source, class... Ts> struct list_of_parameters<Source<Ts...>> {
    using type = type_list<Ts...>;
};

} // namespace detail

/// Target<Ts...> for the types of the list: `transferred<type_list<int, char>, std::tuple>` is `std::tuple<int, char>`.
template <class List, template <class...> class Target> using transferred = typename detail::transfer_types<List, Target>::type;
/// The same for numbers and templates with parameters that are values.
template <class List, template <auto...> class Target> using transferred_numbers = typename detail::transfer_numbers<List, Target>::type;
/// The other direction: the types that a template was made with.
template <class T> using parameters_of = typename detail::list_of_parameters<T>::type;

/// The numbers as an array in static memory: `values.data()`, `values.size()`, usable with `for`. Works for an empty list, too.
template <class List> struct number_values;
template <class T, T... Values> struct number_values<number_list<T, Values...>> {
    static constexpr detail::number_storage<T, Values...> storage{};
    static constexpr const T* data() noexcept { return storage.item; }
    static constexpr std::size_t size() noexcept { return sizeof...(Values); }
    static constexpr const T* begin() noexcept { return data(); }
    static constexpr const T* end() noexcept { return data() + size(); }
    constexpr const T& operator[](std::size_t position) const noexcept { return storage.item[position]; }
};

namespace detail {

template <class List> struct counting;
template <std::size_t... Positions> struct counting<std::index_sequence<Positions...>> {
    using type = number_list<std::size_t, Positions...>;
};

/// Calls `action(position_constant<I>{})` for the I that has this value; it must be less than Count.
template <std::size_t First, std::size_t Count, class Action> constexpr decltype(auto) with_position(std::size_t position, Action&& action)
{
    if constexpr (Count == 1) {
        return std::forward<Action>(action)(position_constant<First>{});
    } else {
        constexpr std::size_t half = Count / 2;
        if (position < First + half)
            return detail::with_position<First, half>(position, std::forward<Action>(action));
        return detail::with_position<First + half, Count - half>(position, std::forward<Action>(action));
    }
}

} // namespace detail

/// The numbers 0, 1, ..., Count - 1.
template <std::size_t Count> using counting_list = typename detail::counting<std::make_index_sequence<Count>>::type;

} // namespace kit

#endif
