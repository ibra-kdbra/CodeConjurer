// The order of two values, also for types that only have operator<.
#ifndef KIT_DETAIL_ORDER_HPP
#define KIT_DETAIL_ORDER_HPP

#include <compare>
#include <concepts>

namespace kit::detail {

template <class A, class B>
concept has_equal = requires(const A& a, const B& b) {
    { a == b } -> std::convertible_to<bool>;
};
template <class A, class B>
concept has_order = std::three_way_comparable_with<A, B> || requires(const A& a, const B& b) {
    { a < b } -> std::convertible_to<bool>;
    { b < a } -> std::convertible_to<bool>;
};

template <class A, class B>
    requires has_order<A, B>
constexpr auto order_of(const A& a, const B& b)
{
    if constexpr (std::three_way_comparable_with<A, B>)
        return a <=> b;
    else
        return a < b ? std::weak_ordering::less : b < a ? std::weak_ordering::greater : std::weak_ordering::equivalent;
}
template <class A, class B = A> using order_type = decltype(detail::order_of(*static_cast<const A*>(nullptr), *static_cast<const B*>(nullptr)));

} // namespace kit::detail

#endif
