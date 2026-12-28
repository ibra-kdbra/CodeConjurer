// opword/detail/range.hpp: recognises everything that a range-based `for` can go through.
#ifndef OPWORD_DETAIL_RANGE_HPP
#define OPWORD_DETAIL_RANGE_HPP

#include <iterator>
#include <type_traits>
#include <utility>

namespace opword::detail {

template <class T, class = void>
struct is_range : std::false_type {};

namespace range_access {
using std::begin;
using std::end;
template <class T>
constexpr auto first(T& range) -> decltype(begin(range))
{
    return begin(range);
}
template <class T>
constexpr auto last(T& range) -> decltype(end(range))
{
    return end(range);
}
}  // namespace range_access

template <class T>
struct is_range<T, std::void_t<decltype(static_cast<bool>(range_access::first(std::declval<T&>()) !=
                                                          range_access::last(std::declval<T&>()))),
                               decltype(*range_access::first(std::declval<T&>()))>> : std::true_type {};

template <class T>
using element_of = std::remove_reference_t<decltype(*range_access::first(std::declval<T&>()))>;

}  // namespace opword::detail

#endif
