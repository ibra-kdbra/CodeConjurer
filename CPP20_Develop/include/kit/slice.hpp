// slice<T>: an address and a count, a view of elements that somebody else owns.
//
//   slice<const T>    the elements can be read
//   slice<T>          the elements can be changed
//   moving_slice<T>   the elements can be moved away; who gets one may empty them
//
// A slice converts from and to std::span.
#ifndef KIT_SLICE_HPP
#define KIT_SLICE_HPP

#include "check.hpp"
#include "forward.hpp"
#include "optional.hpp"

#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace kit {

template <class T> class slice;
template <class T> class moving_slice;

namespace detail {

template <class T> inline constexpr bool is_slice = false;
template <class T> inline constexpr bool is_slice<slice<T>> = true;
template <class T> inline constexpr bool is_moving_slice = false;
template <class T> inline constexpr bool is_moving_slice<moving_slice<T>> = true;

// Something with its elements side by side, whose elements are T, maybe without const. Temporary containers are only good for
// reading, as they are for std::span.
template <class Range, class T>
concept memory_of =
    std::ranges::contiguous_range<Range> && std::ranges::sized_range<Range> && !std::is_array_v<std::remove_cvref_t<Range>> &&
    !is_slice<std::remove_cvref_t<Range>> && !is_moving_slice<std::remove_cvref_t<Range>> &&
    (std::ranges::borrowed_range<Range> || std::is_const_v<T>) &&
    std::is_convertible_v<std::remove_reference_t<std::ranges::range_reference_t<Range>> (*)[], T (*)[]>;

[[noreturn]] inline void throw_out_of_range() { throw std::out_of_range("kit: the position is outside of the range"); }

// Reading and taking parts, for both kinds of slices. Self is the slice, `at_position(i)` gives an element.
template <class Self, class T> class slice_operations {
    constexpr const Self& self() const noexcept { return static_cast<const Self&>(*this); }

public:
    constexpr std::size_t size() const noexcept { return self().size_; }
    constexpr bool empty() const noexcept { return self().size_ == 0; }
    constexpr T* data() const noexcept { return self().data_; }

    /// The element at this position. Contract: position < size().
    constexpr decltype(auto) operator[](std::size_t position) const
    {
        KIT_EXPECT(position < size(), "the position is outside of the slice");
        return Self::pass(data()[position]);
    }
    /// The same, but throws std::out_of_range if there is no such element.
    constexpr decltype(auto) at(std::size_t position) const
    {
        if (position >= size())
            throw_out_of_range();
        return Self::pass(data()[position]);
    }
    /// The first and the last element. Contract: there is one.
    constexpr decltype(auto) front() const { return (*this)[0]; }
    constexpr decltype(auto) back() const
    {
        KIT_EXPECT(!empty(), "the slice is empty");
        return Self::pass(data()[size() - 1]);
    }

    /// The first `count` elements, all but them, the last ones, all but them, and `count` elements from a position on. All are again
    /// slices. Contract: there are as many elements as wanted.
    constexpr Self first(std::size_t count) const
    {
        KIT_EXPECT(count <= size(), "the slice has fewer elements");
        return Self(data(), count);
    }
    constexpr Self without_first(std::size_t count) const
    {
        KIT_EXPECT(count <= size(), "the slice has fewer elements");
        return Self(data() + count, size() - count);
    }
    constexpr Self last(std::size_t count) const
    {
        KIT_EXPECT(count <= size(), "the slice has fewer elements");
        return Self(data() + (size() - count), count);
    }
    constexpr Self without_last(std::size_t count) const
    {
        KIT_EXPECT(count <= size(), "the slice has fewer elements");
        return Self(data(), size() - count);
    }
    constexpr Self middle(std::size_t position, std::size_t count) const
    {
        KIT_EXPECT(position <= size() && count <= size() - position, "the slice has fewer elements");
        return Self(data() + position, count);
    }

    /// The same parts, but if there are fewer elements, the result has as many as there are.
    constexpr Self first_at_most(std::size_t count) const { return first(less_of(count, size())); }
    constexpr Self without_first_at_most(std::size_t count) const { return without_first(less_of(count, size())); }
    constexpr Self last_at_most(std::size_t count) const { return last(less_of(count, size())); }
    constexpr Self without_last_at_most(std::size_t count) const { return without_last(less_of(count, size())); }
    constexpr Self middle_at_most(std::size_t position, std::size_t count) const
    {
        const Self rest = without_first_at_most(position);
        return rest.first_at_most(count);
    }

private:
    static constexpr std::size_t less_of(std::size_t a, std::size_t b) noexcept { return a < b ? a : b; }
};

} // namespace detail

/// A view of elements side by side in memory. Copying it copies an address and a count, never elements. Like a pointer, it is only
/// valid as long as the elements are there. A constant slice<T> still lets the elements be changed.
template <class T> class slice : public detail::slice_operations<slice<T>, T> {
    static_assert(std::is_object_v<T>);
    friend class detail::slice_operations<slice<T>, T>;
    T* data_ = nullptr;
    std::size_t size_ = 0;
    static constexpr T& pass(T& element) noexcept { return element; }

public:
    using element_type = T;
    using value_type = std::remove_cv_t<T>;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using pointer = T*;
    using reference = T&;
    using iterator = T*;

    constexpr slice() noexcept = default;
    constexpr slice(T* data, std::size_t size) noexcept : data_(data), size_(size) {}
    template <std::size_t Count> constexpr slice(T (&elements)[Count]) noexcept : data_(elements), size_(Count) {}
    /// From containers of this library and of the standard library, and from std::span.
    template <class Range>
        requires detail::memory_of<Range, T>
    constexpr slice(Range&& elements) : data_(std::ranges::data(elements)), size_(static_cast<std::size_t>(std::ranges::size(elements)))
    {
    }
    /// A slice for changing becomes a slice for reading, never the other way round.
    template <class U>
        requires(std::is_const_v<T> && std::same_as<U, value_type>)
    constexpr slice(slice<U> other) noexcept : data_(other.data()), size_(other.size())
    {
    }

    constexpr T* begin() const noexcept { return data_; }
    constexpr T* end() const noexcept { return data_ + size_; }
};

template <class T, std::size_t Count> slice(T (&)[Count]) -> slice<T>;
template <class T> slice(T*, std::size_t) -> slice<T>;
template <std::ranges::contiguous_range Range> slice(Range&&) -> slice<std::remove_reference_t<std::ranges::range_reference_t<Range>>>;

/// A slice of this one object.
template <class T> constexpr slice<T> slice_of_one(T& object) noexcept { return slice<T>(std::addressof(object), 1); }
template <class T> void slice_of_one(const T&&) = delete;

/// A view of elements that may be moved away. It has the same operations as slice, but every access gives an rvalue: `auto text =
/// texts[0];` moves the first text. A container that is made from it moves the elements instead of copying them.
template <class T> class moving_slice : public detail::slice_operations<moving_slice<T>, T> {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>, "moving_slice: nothing can be moved out of constant elements");
    friend class detail::slice_operations<moving_slice<T>, T>;
    T* data_ = nullptr;
    std::size_t size_ = 0;
    static constexpr T&& pass(T& element) noexcept { return std::move(element); }

public:
    using element_type = T;
    using value_type = std::remove_cv_t<T>;
    using size_type = std::size_t;

    constexpr moving_slice() noexcept = default;
    constexpr moving_slice(T* data, std::size_t size) noexcept : data_(data), size_(size) {}
    /// Never without being asked for: a slice for changing does not allow moving.
    constexpr explicit moving_slice(slice<T> elements) noexcept : data_(elements.data()), size_(elements.size()) {}

    constexpr std::move_iterator<T*> begin() const noexcept { return std::move_iterator<T*>(data_); }
    constexpr std::move_iterator<T*> end() const noexcept { return std::move_iterator<T*>(data_ + size_); }
};

/// Allows to move the elements of this container, array or slice away.
template <class Range> constexpr auto moving(Range&& elements) noexcept
{
    const slice all(elements);
    return moving_slice<typename decltype(all)::element_type>(all);
}

/// Two slices are equal if they have the same count and equal elements.
template <class T, class U>
    requires requires(const T& a, const U& b) {
        { a == b } -> std::convertible_to<bool>;
    }
constexpr bool operator==(slice<T> a, slice<U> b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!static_cast<bool>(std::as_const(a.data()[i]) == std::as_const(b.data()[i])))
            return false;
    return true;
}

namespace detail {
template <class T, class Before> constexpr optional<T&> extreme(slice<T> elements, Before&& before)
{
    if (elements.empty())
        return none;
    T* found = elements.data();
    for (T& element : elements)
        if (before(std::as_const(*found), std::as_const(element)))
            found = std::addressof(element);
    return *found;
}
} // namespace detail

/// The largest and the smallest element, by `<`. If several are equal, it is the first one. Empty for an empty slice. Linear time.
template <class T> constexpr optional<T&> largest(slice<T> elements)
{
    return detail::extreme(elements, [](const T& found, const T& element) { return static_cast<bool>(found < element); });
}
template <class T> constexpr optional<T&> smallest(slice<T> elements)
{
    return detail::extreme(elements, [](const T& found, const T& element) { return static_cast<bool>(element < found); });
}
/// The same for a container. It must not be a temporary object, because the result refers to one of its elements.
template <class Range>
    requires(!detail::is_slice<std::remove_cvref_t<Range>> && std::ranges::contiguous_range<Range&>)
constexpr auto largest(Range& elements)
{
    return kit::largest(slice(elements));
}
template <class Range>
    requires(!detail::is_slice<std::remove_cvref_t<Range>> && std::ranges::contiguous_range<Range&>)
constexpr auto smallest(Range& elements)
{
    return kit::smallest(slice(elements));
}

} // namespace kit

template <class T> inline constexpr bool std::ranges::enable_borrowed_range<kit::slice<T>> = true;
template <class T> inline constexpr bool std::ranges::enable_view<kit::slice<T>> = true;
template <class T> inline constexpr bool std::ranges::enable_borrowed_range<kit::moving_slice<T>> = true;

#endif
