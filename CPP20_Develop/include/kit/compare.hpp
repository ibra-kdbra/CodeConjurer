// == and <=> for tuple, optional, compact_optional, variant and sparse_record. They exist if all content can be compared.
//
// The results are those of the standard types: an optional without a value comes before every value, a variant is first compared by the
// position of its alternative, a tuple element by element. Types that only have `<` are ordered, too, as std::weak_ordering.
#ifndef KIT_COMPARE_HPP
#define KIT_COMPARE_HPP

#include "detail/order.hpp"
#include "forward.hpp"
#include "types.hpp"

#include <compare>
#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace kit {

namespace detail {
// The weakest of these orders.
template <class... Orders>
using common_order = std::conditional_t<all<std::is_same_v<Orders, std::strong_ordering>...>, std::strong_ordering,
                                        std::conditional_t<contains<std::partial_ordering>(type_list<Orders...>{}), std::partial_ordering, std::weak_ordering>>;
} // namespace detail

// ---- tuple ----

template <class... Ts, class... Us>
    requires(sizeof...(Ts) == sizeof...(Us) && detail::all<detail::has_equal<Ts, Us>...>)
constexpr bool operator==(const tuple<Ts...>& a, const tuple<Us...>& b)
{
    return [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
        bool same = true;
        detail::run({(same = same && static_cast<bool>(a.template raw<Positions>() == b.template raw<Positions>()), true)..., true});
        return same;
    }(std::index_sequence_for<Ts...>{});
}
template <class... Ts, class... Us>
    requires(sizeof...(Ts) == sizeof...(Us) && detail::all<detail::has_order<Ts, Us>...>)
constexpr auto operator<=>(const tuple<Ts...>& a, const tuple<Us...>& b)
{
    using result = detail::common_order<detail::order_type<std::remove_cvref_t<Ts>, std::remove_cvref_t<Us>>...>;
    return [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
        result order = std::strong_ordering::equal;
        detail::run({(order == 0 ? static_cast<void>(order = detail::order_of(a.template raw<Positions>(), b.template raw<Positions>())) : void(), true)..., true});
        return order;
    }(std::index_sequence_for<Ts...>{});
}

// ---- optional and compact_optional, also mixed; references are compared by their objects ----

namespace detail {
template <class T>
concept any_optional = is_optional<T>;
template <class T> using content_of = typename T::value_type;
template <class T, class Optional>
concept no_optional = !is_optional<T> && !std::same_as<T, none_t> && !std::same_as<Optional, void>;
} // namespace detail

template <detail::any_optional A, detail::any_optional B>
    requires detail::has_equal<detail::content_of<A>, detail::content_of<B>>
constexpr bool operator==(const A& a, const B& b)
{
    return a.has_value() == b.has_value() && (!a.has_value() || static_cast<bool>(*a == *b));
}
template <detail::any_optional A, detail::any_optional B>
    requires detail::has_order<detail::content_of<A>, detail::content_of<B>>
constexpr auto operator<=>(const A& a, const B& b)
{
    using result = detail::order_type<detail::content_of<A>, detail::content_of<B>>;
    if (a.has_value() && b.has_value())
        return result(detail::order_of(*a, *b));
    return result(a.has_value() <=> b.has_value());
}
template <detail::any_optional A> constexpr bool operator==(const A& a, const none_t&) noexcept { return !a.has_value(); }
template <detail::any_optional A> constexpr std::strong_ordering operator<=>(const A& a, const none_t&) noexcept { return a.has_value() <=> false; }

template <detail::any_optional A, detail::no_optional<A> B>
    requires detail::has_equal<detail::content_of<A>, B>
constexpr bool operator==(const A& a, const B& b)
{
    return a.has_value() && static_cast<bool>(*a == b);
}
template <detail::any_optional A, detail::no_optional<A> B>
    requires detail::has_order<detail::content_of<A>, B>
constexpr auto operator<=>(const A& a, const B& b)
{
    using result = detail::order_type<detail::content_of<A>, B>;
    if (a.has_value())
        return result(detail::order_of(*a, b));
    return result(std::strong_ordering::less);
}

// ---- variant ----

template <class... Ts>
    requires(detail::all<detail::has_equal<Ts, Ts>...>)
constexpr bool operator==(const variant<Ts...>& a, const variant<Ts...>& b)
{
    if (a.position() != b.position())
        return false;
    return a.is_valueless() || detail::with_position<0, sizeof...(Ts)>(a.position(), [&](auto position) {
        return static_cast<bool>(a.template raw<position>() == b.template raw<position>());
    });
}
template <class... Ts>
    requires(detail::all<detail::has_order<Ts, Ts>...>)
constexpr auto operator<=>(const variant<Ts...>& a, const variant<Ts...>& b)
{
    using result = detail::common_order<detail::order_type<Ts>...>;
    if (a.is_valueless() || b.is_valueless())
        return result(!a.is_valueless() <=> !b.is_valueless());
    if (a.position() != b.position())
        return result(a.position() <=> b.position());
    return detail::with_position<0, sizeof...(Ts)>(
        a.position(), [&](auto position) -> result { return detail::order_of(a.template raw<position>(), b.template raw<position>()); });
}

// ---- sparse_record ----

/// Equal if the same types are there and their values are equal. There is no order.
template <class... Ts>
    requires(detail::all<detail::has_equal<Ts, Ts>...>)
bool operator==(const sparse_record<Ts...>& a, const sparse_record<Ts...>& b)
{
    if (!(a.existing() == b.existing()))
        return false;
    bool equal = true;
    a.for_each_with_position([&](auto position, const auto& value) { equal = equal && static_cast<bool>(value == *b.template get<position>()); });
    return equal;
}

} // namespace kit

#endif
