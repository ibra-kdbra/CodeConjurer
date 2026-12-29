// Two sequences at once, and a sequence with running numbers:
//
//   for (auto [name, age] : kit::zip(names, ages))
//   for (auto [position, name] : kit::enumerate(names))
//
// Both take every range, also generators and temporary containers, which live as long as the loop.
#ifndef KIT_ITERATE_HPP
#define KIT_ITERATE_HPP

#include "detail/range_box.hpp"

#include <cstddef>
#include <iterator>
#include <ranges>
#include <type_traits>
#include <utility>

namespace kit {

/// What `enumerate` gives. The value is a reference to the element, or the element itself if the range makes its elements while iterating.
template <class Reference> struct numbered {
    std::size_t position;
    Reference value;
};

namespace detail {

template <class Range> using plain_range = std::remove_reference_t<Range>;

template <class First, class Second> class zip_view {
    range_box<First> first_;
    range_box<Second> second_;

    struct sentinel {
        std::ranges::sentinel_t<plain_range<First>> first;
        std::ranges::sentinel_t<plain_range<Second>> second;
    };
    struct iterator {
        std::ranges::iterator_t<plain_range<First>> first;
        std::ranges::iterator_t<plain_range<Second>> second;

        using reference = std::pair<std::ranges::range_reference_t<plain_range<First>>, std::ranges::range_reference_t<plain_range<Second>>>;
        using value_type = std::pair<std::ranges::range_value_t<plain_range<First>>, std::ranges::range_value_t<plain_range<Second>>>;
        using difference_type = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        constexpr reference operator*() const { return reference(*first, *second); }
        constexpr iterator& operator++()
        {
            ++first;
            ++second;
            return *this;
        }
        constexpr void operator++(int) { ++*this; }
        // The shorter sequence decides.
        friend constexpr bool operator==(const iterator& place, const sentinel& end)
        {
            return static_cast<bool>(place.first == end.first) || static_cast<bool>(place.second == end.second);
        }
    };

public:
    constexpr zip_view(First&& first, Second&& second) : first_(std::forward<First>(first)), second_(std::forward<Second>(second)) {}
    constexpr iterator begin() { return iterator{std::ranges::begin(first_.get()), std::ranges::begin(second_.get())}; }
    constexpr sentinel end() { return sentinel{std::ranges::end(first_.get()), std::ranges::end(second_.get())}; }
};

template <class Range> class enumerate_view {
    range_box<Range> range_;

    struct sentinel {
        std::ranges::sentinel_t<plain_range<Range>> end;
    };
    struct iterator {
        std::ranges::iterator_t<plain_range<Range>> place;
        std::size_t position = 0;

        using reference = numbered<std::ranges::range_reference_t<plain_range<Range>>>;
        using value_type = reference;
        using difference_type = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        constexpr reference operator*() const { return reference{position, *place}; }
        constexpr iterator& operator++()
        {
            ++place;
            ++position;
            return *this;
        }
        constexpr void operator++(int) { ++*this; }
        friend constexpr bool operator==(const iterator& at, const sentinel& last) { return static_cast<bool>(at.place == last.end); }
    };

public:
    constexpr explicit enumerate_view(Range&& range) : range_(std::forward<Range>(range)) {}
    constexpr iterator begin() { return iterator{std::ranges::begin(range_.get())}; }
    constexpr sentinel end() { return sentinel{std::ranges::end(range_.get())}; }
};

} // namespace detail

/// Pairs of the elements at the same position. If the lengths differ, the shorter sequence decides, and the rest of the longer one is not
/// visited. For ranges that can only be gone through once, one element of the longer one may already have been taken.
template <std::ranges::input_range First, std::ranges::input_range Second> constexpr auto zip(First&& first, Second&& second)
{
    return detail::zip_view<First, Second>(std::forward<First>(first), std::forward<Second>(second));
}

/// Each element with its number, starting with 0: objects with the members `position` and `value`.
template <std::ranges::input_range Range> constexpr auto enumerate(Range&& range)
{
    return detail::enumerate_view<Range>(std::forward<Range>(range));
}

} // namespace kit

#endif
