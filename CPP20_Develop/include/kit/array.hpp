// Arrays that own their elements:
//
//   fixed_array<T, Count>   the length is known when compiling, the elements are in the object
//   heap_array<T>           the length is chosen when the array is made and stays the same, the elements are in one block
//   growing_array<T>        the length changes, the elements are in one block
//
// All of them are made in the same ways: from values, from a slice (copies), from a moving_slice (moves), with default elements, or
// with open elements, whose content is not set. An empty array allocates nothing. An array that was moved from is empty.
#ifndef KIT_ARRAY_HPP
#define KIT_ARRAY_HPP

#include "check.hpp"
#include "forward.hpp"
#include "slice.hpp"

#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace kit {
namespace detail {

template <class T> inline constexpr std::size_t most_elements = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)()) / sizeof(T);

template <class T> constexpr void check_size(std::size_t count)
{
    if (count > most_elements<T>)
        throw std::length_error("kit: an array cannot have so many elements");
}

// Memory for elements, without the elements. Gives the memory back if an exception ends its block.
template <class T> struct raw_block {
    T* data = nullptr;
    std::size_t capacity = 0;

    constexpr raw_block() noexcept = default;
    constexpr explicit raw_block(std::size_t count)
    {
        check_size<T>(count);
        if (count > 0)
            data = std::allocator<T>().allocate(count);
        capacity = count;
    }
    raw_block(const raw_block&) = delete;
    raw_block& operator=(const raw_block&) = delete;
    constexpr ~raw_block()
    {
        if (data)
            std::allocator<T>().deallocate(data, capacity);
    }
    constexpr void swap(raw_block& other) noexcept
    {
        std::swap(data, other.data);
        std::swap(capacity, other.capacity);
    }
};

// Counts the elements that are complete and destroys them if an exception ends its block.
template <class T> struct building {
    T* begin;
    std::size_t made = 0;
    constexpr explicit building(T* place) noexcept : begin(place) {}
    building(const building&) = delete;
    building& operator=(const building&) = delete;
    constexpr ~building() { std::destroy_n(begin, made); }

    template <class... Arguments> constexpr void add(Arguments&&... arguments)
    {
        std::construct_at(begin + made, std::forward<Arguments>(arguments)...);
        ++made;
    }
    constexpr void add_default(std::size_t count)
    {
        for (std::size_t i = 0; i < count; ++i)
            add();
    }
    constexpr void add_open(std::size_t count)
    {
        if (std::is_constant_evaluated())
            add_default(count);
        else
            made += count; // these objects begin to live with their memory
    }
    constexpr void copy(slice<const T> source)
    {
        for (const T& element : source)
            add(element);
    }
    constexpr void move(T* source, std::size_t count)
    {
        for (std::size_t i = 0; i < count; ++i)
            add(std::move(source[i]));
    }
    // Copies if a move could fail, so that the source is still complete afterwards.
    constexpr void move_if_safe(T* source, std::size_t count)
    {
        for (std::size_t i = 0; i < count; ++i)
            add(std::move_if_noexcept(source[i]));
    }
    constexpr std::size_t finish() noexcept { return std::exchange(made, 0); }
};

template <class T> inline constexpr bool can_be_open = std::is_trivially_default_constructible_v<T> && std::is_trivially_destructible_v<T>;

// Is this one argument for a constructor from values, or for a copy, or for a constructor from a slice?
template <class Array, class T, class... Us> inline constexpr bool are_values = sizeof...(Us) > 0 && (std::is_constructible_v<T, Us> && ...);
template <class Array, class T, class U>
inline constexpr bool are_values<Array, T, U> =
    std::is_constructible_v<T, U> && !std::is_base_of_v<Array, std::remove_cvref_t<U>> && !std::is_convertible_v<U, slice<const T>> &&
    !std::same_as<std::remove_cvref_t<U>, moving_slice<T>>;

template <class... Us> struct common_element;
template <class First, class... Rest> struct common_element<First, Rest...> {
    using type = std::decay_t<First>;
    static constexpr bool good = (std::same_as<type, std::decay_t<Rest>> && ...);
};
template <class... Us>
concept same_elements = sizeof...(Us) > 0 && common_element<Us...>::good && (sizeof...(Us) > 1 || !(std::ranges::contiguous_range<Us> || ...) || (std::is_array_v<std::remove_cvref_t<Us>> || ...)) && !(is_moving_slice<std::remove_cvref_t<Us>> || ...);

// What can be done with every array. Self has data() and size().
template <class Self, class T> class array_operations {
    constexpr Self& self() noexcept { return static_cast<Self&>(*this); }
    constexpr const Self& self() const noexcept { return static_cast<const Self&>(*this); }

public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference = T&;
    using const_reference = const T&;
    using iterator = T*;
    using const_iterator = const T*;

    constexpr bool empty() const noexcept { return self().size() == 0; }
    constexpr T* begin() noexcept { return self().data(); }
    constexpr T* end() noexcept { return self().data() + self().size(); }
    constexpr const T* begin() const noexcept { return self().data(); }
    constexpr const T* end() const noexcept { return self().data() + self().size(); }

    /// The element at this position. Contract: position < size().
    constexpr T& operator[](std::size_t position)
    {
        KIT_EXPECT(position < self().size(), "the position is outside of the array");
        return self().data()[position];
    }
    constexpr const T& operator[](std::size_t position) const
    {
        KIT_EXPECT(position < self().size(), "the position is outside of the array");
        return self().data()[position];
    }
    /// The same, but throws std::out_of_range if there is no such element.
    constexpr T& at(std::size_t position)
    {
        if (position >= self().size())
            throw_out_of_range();
        return self().data()[position];
    }
    constexpr const T& at(std::size_t position) const
    {
        if (position >= self().size())
            throw_out_of_range();
        return self().data()[position];
    }
    /// The first and the last element. Contract: there is one.
    constexpr T& front() { return (*this)[0]; }
    constexpr const T& front() const { return (*this)[0]; }
    constexpr T& back()
    {
        KIT_EXPECT(!empty(), "the array is empty");
        return self().data()[self().size() - 1];
    }
    constexpr const T& back() const
    {
        KIT_EXPECT(!empty(), "the array is empty");
        return self().data()[self().size() - 1];
    }

    /// All elements as a slice, which has more operations.
    constexpr slice<T> all() noexcept { return slice<T>(self().data(), self().size()); }
    constexpr slice<const T> all() const noexcept { return slice<const T>(self().data(), self().size()); }

    friend constexpr bool operator==(const Self& a, const Self& b)
        requires std::equality_comparable<T>
    {
        return a.all() == b.all();
    }
};

} // namespace detail

// ---- fixed length, in the object ----

/// Count elements in the object itself. Compared with std::array its elements always have a value (0 for numbers), it can be made from
/// slices, and it checks positions. The length can be 0.
template <class T, std::size_t Count> class fixed_array : public detail::array_operations<fixed_array<T, Count>, T> {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>);
    T item_[Count];

    struct open_mark {};
    constexpr explicit fixed_array(open_mark) {}

    static constexpr std::size_t checked(std::size_t count)
    {
        if (count != Count)
            throw std::length_error("kit: the slice has another length than the fixed array");
        return 0;
    }
    template <std::size_t... Positions>
    constexpr fixed_array(std::index_sequence<Positions...>, const T* source, std::size_t offset) : item_{T(source[offset + Positions])...}
    {
    }
    template <std::size_t... Positions>
    constexpr fixed_array(std::index_sequence<Positions...>, T* source, std::size_t offset) : item_{T(std::move(source[offset + Positions]))...}
    {
    }

public:
    /// Every element has its default value.
    constexpr fixed_array()
        requires std::is_default_constructible_v<T>
        : item_{}
    {
    }
    /// From values, as many as there are elements.
    template <class... Us>
        requires(sizeof...(Us) == Count && detail::are_values<fixed_array, T, Us...>)
    constexpr explicit(sizeof...(Us) == 1) fixed_array(Us&&... values) : item_{static_cast<T>(std::forward<Us>(values))...}
    {
    }
    /// Copies the elements of the slice, or moves them. Throws std::length_error if their count is another one.
    constexpr explicit fixed_array(slice<const T> elements)
        requires std::is_copy_constructible_v<T>
        : fixed_array(std::make_index_sequence<Count>{}, elements.data(), checked(elements.size()))
    {
    }
    constexpr explicit fixed_array(moving_slice<T> elements)
        requires std::is_move_constructible_v<T>
        : fixed_array(std::make_index_sequence<Count>{}, elements.data(), checked(elements.size()))
    {
    }
    /// An array whose content is not set, for callers that write all elements at once. Only for types without a constructor.
    static constexpr fixed_array open()
        requires detail::can_be_open<T>
    {
        if (std::is_constant_evaluated())
            return fixed_array();
        return fixed_array(open_mark{});
    }

    static constexpr std::size_t size() noexcept { return Count; }
    constexpr T* data() noexcept { return item_; }
    constexpr const T* data() const noexcept { return item_; }
};

template <class T> class fixed_array<T, 0> : public detail::array_operations<fixed_array<T, 0>, T> {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>);

public:
    constexpr fixed_array() noexcept = default;
    constexpr explicit fixed_array(slice<const T> elements)
    {
        if (!elements.empty())
            throw std::length_error("kit: the slice has another length than the fixed array");
    }
    constexpr explicit fixed_array(moving_slice<T> elements) : fixed_array(slice<const T>(elements.data(), elements.size())) {}
    static constexpr fixed_array open() noexcept { return {}; }
    static constexpr std::size_t size() noexcept { return 0; }
    constexpr T* data() noexcept { return nullptr; }
    constexpr const T* data() const noexcept { return nullptr; }
};

template <class... Us>
    requires(sizeof...(Us) > 0 && detail::common_element<Us...>::good)
fixed_array(Us&&...) -> fixed_array<typename detail::common_element<Us...>::type, sizeof...(Us)>;

// ---- fixed length, in one block ----

/// Elements in one block, whose number does not change. Compared with std::vector it is smaller by one number, and nobody can change its
/// length by accident; compared with std::unique_ptr<T[]> it knows its length and can be copied.
template <class T> class heap_array : public detail::array_operations<heap_array<T>, T> {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>);
    T* data_ = nullptr;
    std::size_t size_ = 0;

    // The constructor of an empty array is complete before `fill` is called, so the destructor is responsible from then on.
    template <class Fill> constexpr void build(std::size_t count, Fill&& fill)
    {
        detail::raw_block<T> block(count);
        detail::building<T> elements(block.data);
        fill(elements);
        size_ = elements.finish();
        data_ = std::exchange(block.data, nullptr);
    }

public:
    constexpr heap_array() noexcept = default;

    /// From values: each argument is one element.
    template <class... Us>
        requires detail::are_values<heap_array, T, Us...>
    constexpr explicit(sizeof...(Us) == 1) heap_array(Us&&... values) : heap_array()
    {
        build(sizeof...(Us), [&](auto& elements) { (elements.add(std::forward<Us>(values)), ...); });
    }
    /// Copies the elements of the slice, or moves them.
    constexpr explicit heap_array(slice<const T> elements)
        requires std::is_copy_constructible_v<T>
        : heap_array()
    {
        build(elements.size(), [&](auto& own) { own.copy(elements); });
    }
    constexpr explicit heap_array(moving_slice<T> elements)
        requires std::is_move_constructible_v<T>
        : heap_array()
    {
        build(elements.size(), [&](auto& own) { own.move(elements.data(), elements.size()); });
    }
    /// `count` elements with their default value, 0 for numbers and nullptr for pointers. Throws std::length_error if there are too many.
    static constexpr heap_array with_defaults(std::size_t count)
        requires std::is_default_constructible_v<T>
    {
        heap_array result;
        result.build(count, [&](auto& elements) { elements.add_default(count); });
        return result;
    }
    /// `count` elements whose content is not set, for callers that write all of them at once.
    static constexpr heap_array open(std::size_t count)
        requires detail::can_be_open<T>
    {
        heap_array result;
        result.build(count, [&](auto& elements) { elements.add_open(count); });
        return result;
    }

    constexpr heap_array(const heap_array& other)
        requires std::is_copy_constructible_v<T>
        : heap_array(other.all())
    {
    }
    constexpr heap_array(heap_array&& other) noexcept : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)) {}
    /// If copying fails, nothing changes.
    constexpr heap_array& operator=(const heap_array& other)
        requires std::is_copy_constructible_v<T>
    {
        if (this != std::addressof(other))
            *this = heap_array(other);
        return *this;
    }
    constexpr heap_array& operator=(heap_array&& other) noexcept
    {
        heap_array(std::move(other)).swap(*this);
        return *this;
    }
    constexpr ~heap_array()
    {
        std::destroy_n(data_, size_);
        if (data_)
            std::allocator<T>().deallocate(data_, size_);
    }

    constexpr std::size_t size() const noexcept { return size_; }
    constexpr T* data() noexcept { return data_; }
    constexpr const T* data() const noexcept { return data_; }
    constexpr void swap(heap_array& other) noexcept
    {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
    }
    friend constexpr void swap(heap_array& a, heap_array& b) noexcept { a.swap(b); }
};

template <class... Us>
    requires detail::same_elements<Us...>
heap_array(Us&&...) -> heap_array<typename detail::common_element<Us...>::type>;
template <class T> heap_array(slice<T>) -> heap_array<std::remove_const_t<T>>;
template <class T> heap_array(moving_slice<T>) -> heap_array<T>;

// ---- changing length ----

/// Elements in one block, whose number changes. When the block is full, a larger one replaces it (by half), so adding one element at a
/// time needs constant time on average. Every argument can be an element, or a part, of the array itself.
///
/// Exceptions: adding at the end and reserving change nothing if they fail, unless T can only be moved and its move fails. If
/// replacing or removing in the middle fails, the array has valid elements, but maybe not the wanted ones.
///
/// Compared with std::vector: whole slices are added, replaced and moved in one step; `growing_array{3, 0}` always has these two elements; and
/// elements without a default value can be used where possible. There are no iterators for changing it, only positions, no allocator, and
/// growing_array<bool> has nothing special.
template <class T> class growing_array : public detail::array_operations<growing_array<T>, T> {
    static_assert(std::is_object_v<T> && !std::is_const_v<T>);
    T* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;

    // Can the elements move inside the block, or do they need a new one?
    static constexpr bool can_shift = std::is_move_constructible_v<T> && std::is_move_assignable_v<T>;

    constexpr std::size_t larger_capacity(std::size_t needed) const
    {
        detail::check_size<T>(needed);
        const std::size_t half_more = capacity_ + capacity_ / 2; // cannot overflow, a capacity is at most half of all numbers
        const std::size_t wanted = half_more < 4 ? 4 : half_more;
        return needed > wanted || wanted > detail::most_elements<T> ? needed : wanted;
    }
    constexpr std::size_t size_with(std::size_t more) const
    {
        if (more > detail::most_elements<T> - size_)
            throw std::length_error("kit: an array cannot have so many elements");
        return size_ + more;
    }
    // Takes a complete block instead of the own one.
    constexpr void replace_block(detail::raw_block<T>& block, std::size_t size) noexcept
    {
        std::destroy_n(data_, size_);
        std::swap(data_, block.data);
        std::swap(capacity_, block.capacity);
        size_ = size;
    }

    // Adds elements at the end. `add(elements)` makes them with the functions of `building`. They are made before anything else
    // moves, so they can be copies of elements of this array.
    template <class Add> constexpr void add_at_end(std::size_t count, Add&& add)
    {
        const std::size_t size = size_with(count);
        if (size <= capacity_) {
            detail::building<T> added(data_ + size_);
            add(added);
            size_ += added.finish();
            return;
        }
        detail::raw_block<T> block(larger_capacity(size));
        detail::building<T> added(block.data + size_);
        add(added);
        detail::building<T> old(block.data);
        old.move_if_safe(data_, size_);
        old.finish();
        added.finish();
        replace_block(block, size);
    }

    // Replaces a part by `count` elements. put(place, i) assigns, make(elements, i) constructs the new element i.
    template <class Put, class Make>
    constexpr void replace_part(std::size_t position, std::size_t removed, std::size_t count, bool from_here, Put&& put, Make&& make)
    {
        KIT_EXPECT(position <= size_ && removed <= size_ - position, "the part to replace is outside of the array");
        const std::size_t rest = size_ - position - removed;
        detail::check_size<T>(position + rest);
        if (count > detail::most_elements<T> - (position + rest))
            throw std::length_error("kit: an array cannot have so many elements");
        const std::size_t size = position + rest + count;

        if (!can_shift || from_here || size > capacity_) {
            detail::raw_block<T> block(size > capacity_ ? larger_capacity(size) : capacity_);
            detail::building<T> added(block.data + position);
            for (std::size_t i = 0; i < count; ++i)
                make(added, i);
            detail::building<T> before(block.data);
            before.move_if_safe(data_, position);
            detail::building<T> behind(block.data + position + count);
            behind.move_if_safe(data_ + position + removed, rest);
            added.finish();
            before.finish();
            behind.finish();
            replace_block(block, size);
            return;
        }
        if constexpr (can_shift) {
            T* const gap = data_ + position;
            if (count <= removed) {
                for (std::size_t i = 0; i < count; ++i)
                    put(gap[i], i);
                if (count < removed) {
                    std::move(gap + removed, data_ + size_, gap + count);
                    std::destroy_n(data_ + size, size_ - size);
                    size_ = size;
                }
                return;
            }
            // The elements behind the gap move by `distance`. First everything that lies behind the old end is constructed.
            const std::size_t distance = count - removed;
            const std::size_t old_size = size_;
            if (distance >= rest) {
                detail::building<T> added(data_ + old_size);
                for (std::size_t i = removed + rest; i < count; ++i)
                    make(added, i);
                added.move(gap + removed, rest);
                size_ += added.finish();
            } else {
                detail::building<T> moved(data_ + old_size);
                moved.move(data_ + (old_size - distance), distance);
                size_ += moved.finish();
                std::move_backward(gap + removed, data_ + (old_size - distance), data_ + old_size);
            }
            for (std::size_t i = 0; i < (count < removed + rest ? count : removed + rest); ++i)
                put(gap[i], i);
        }
    }
    constexpr bool is_own(const T* data, std::size_t count) const noexcept
    {
        if (count == 0 || size_ == 0)
            return false;
        if (std::is_constant_evaluated()) {
            for (std::size_t i = 0; i < size_; ++i)
                for (std::size_t k = 0; k < count; ++k)
                    if (data_ + i == data + k)
                        return true;
            return false;
        }
        return std::less<>{}(data, static_cast<const T*>(data_ + size_)) && std::less<>{}(static_cast<const T*>(data_), data + count);
    }

public:
    constexpr growing_array() noexcept = default;

    /// From values: each argument is one element.
    template <class... Us>
        requires detail::are_values<growing_array, T, Us...>
    constexpr explicit(sizeof...(Us) == 1) growing_array(Us&&... values) : growing_array()
    {
        reserve(sizeof...(Us));
        (emplace_back(std::forward<Us>(values)), ...);
    }
    /// Copies the elements of the slice, or moves them.
    constexpr explicit growing_array(slice<const T> elements)
        requires std::is_copy_constructible_v<T>
        : growing_array()
    {
        reserve(elements.size());
        append(elements);
    }
    constexpr explicit growing_array(moving_slice<T> elements)
        requires std::is_move_constructible_v<T>
        : growing_array()
    {
        reserve(elements.size());
        append(elements);
    }
    /// `count` elements with their default value, 0 for numbers and nullptr for pointers. Throws std::length_error if there are too many.
    static constexpr growing_array with_defaults(std::size_t count)
        requires std::is_default_constructible_v<T>
    {
        growing_array result;
        result.reserve(count);
        result.append_defaults(count);
        return result;
    }
    /// `count` elements whose content is not set, for callers that write all of them at once.
    static constexpr growing_array open(std::size_t count)
        requires detail::can_be_open<T>
    {
        growing_array result;
        result.reserve(count);
        result.append_open(count);
        return result;
    }

    constexpr growing_array(const growing_array& other)
        requires std::is_copy_constructible_v<T>
        : growing_array(other.all())
    {
    }
    constexpr growing_array(growing_array&& other) noexcept
        : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)), capacity_(std::exchange(other.capacity_, 0))
    {
    }
    /// If copying fails, nothing changes.
    constexpr growing_array& operator=(const growing_array& other)
        requires std::is_copy_constructible_v<T>
    {
        if (this != std::addressof(other))
            *this = growing_array(other);
        return *this;
    }
    constexpr growing_array& operator=(growing_array&& other) noexcept
    {
        growing_array(std::move(other)).swap(*this);
        return *this;
    }
    constexpr ~growing_array()
    {
        std::destroy_n(data_, size_);
        if (data_)
            std::allocator<T>().deallocate(data_, capacity_);
    }

    constexpr std::size_t size() const noexcept { return size_; }
    constexpr std::size_t capacity() const noexcept { return capacity_; }
    constexpr T* data() noexcept { return data_; }
    constexpr const T* data() const noexcept { return data_; }

    // ---- at the end ----

    /// Adds one element.
    constexpr void push_back(const T& value) { emplace_back(value); }
    constexpr void push_back(T&& value) { emplace_back(std::move(value)); }
    /// Adds an element that is made from these arguments, and returns it.
    template <class... Arguments>
        requires std::is_constructible_v<T, Arguments...>
    constexpr T& emplace_back(Arguments&&... arguments)
    {
        add_at_end(1, [&](auto& elements) { elements.add(std::forward<Arguments>(arguments)...); });
        return data_[size_ - 1];
    }
    /// Adds copies of the elements of the slice, or moves them.
    constexpr void append(slice<const T> elements)
        requires std::is_copy_constructible_v<T>
    {
        add_at_end(elements.size(), [&](auto& own) { own.copy(elements); });
    }
    constexpr void append(moving_slice<T> elements)
        requires std::is_move_constructible_v<T>
    {
        add_at_end(elements.size(), [&](auto& own) { own.move(elements.data(), elements.size()); });
    }
    /// Adds `count` elements with their default value.
    constexpr void append_defaults(std::size_t count)
        requires std::is_default_constructible_v<T>
    {
        add_at_end(count, [&](auto& elements) { elements.add_default(count); });
    }
    /// Adds `count` elements whose content is not set, and returns them.
    constexpr slice<T> append_open(std::size_t count)
        requires detail::can_be_open<T>
    {
        add_at_end(count, [&](auto& elements) { elements.add_open(count); });
        return slice<T>(data_ + (size_ - count), count);
    }
    /// Removes the last element. Contract: there is one.
    constexpr void pop_back()
    {
        KIT_EXPECT(size_ > 0, "the array is empty");
        std::destroy_at(data_ + --size_);
    }

    // ---- anywhere ----

    /// Replaces `removed` elements from `position` on by the elements of the slice. Contract: these elements exist.
    constexpr void splice(std::size_t position, std::size_t removed, slice<const T> elements)
        requires std::is_copy_constructible_v<T>
    {
        const auto put = [&](T& place, std::size_t i) {
            if constexpr (std::is_copy_assignable_v<T>)
                place = elements[i];
            else
                place = T(elements[i]);
        };
        replace_part(position, removed, elements.size(), is_own(elements.data(), elements.size()), put,
                     [&](auto& own, std::size_t i) { own.add(elements[i]); });
    }
    /// The same, but the elements move. They must not be elements of this array that stay in it.
    constexpr void splice(std::size_t position, std::size_t removed, moving_slice<T> elements)
        requires std::is_move_constructible_v<T>
    {
        replace_part(
            position, removed, elements.size(), is_own(elements.data(), elements.size()), [&](T& place, std::size_t i) { place = elements[i]; },
            [&](auto& own, std::size_t i) { own.add(elements[i]); });
    }
    /// Inserts one element in front of `position`, or at the end if position is size().
    constexpr void insert(std::size_t position, T value)
        requires std::is_move_constructible_v<T>
    {
        splice(position, 0, moving_slice<T>(std::addressof(value), 1));
    }
    /// Removes `count` elements from `position` on. The others keep their order. Contract: these elements exist.
    constexpr void remove(std::size_t position, std::size_t count = 1)
        requires std::is_move_constructible_v<T>
    {
        splice(position, count, moving_slice<T>());
    }
    /// Removes all elements. The memory stays.
    constexpr void clear() noexcept
    {
        std::destroy_n(data_, size_);
        size_ = 0;
    }

    // ---- memory ----

    /// Provides memory for `count` elements in total, or for `count` more than there are. Throws std::length_error if that is
    /// impossible, before anything is allocated.
    constexpr void reserve(std::size_t count)
    {
        detail::check_size<T>(count);
        if (count > capacity_)
            change_capacity(count);
    }
    constexpr void reserve_more(std::size_t count)
    {
        const std::size_t size = size_with(count);
        if (size > capacity_)
            change_capacity(larger_capacity(size));
    }
    /// Gives back memory that is not used.
    constexpr void shrink_to_fit()
    {
        if (capacity_ > size_)
            change_capacity(size_);
    }

    constexpr void swap(growing_array& other) noexcept
    {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
        std::swap(capacity_, other.capacity_);
    }
    friend constexpr void swap(growing_array& a, growing_array& b) noexcept { a.swap(b); }

private:
    constexpr void change_capacity(std::size_t capacity)
    {
        detail::raw_block<T> block(capacity);
        detail::building<T> elements(block.data);
        elements.move_if_safe(data_, size_);
        replace_block(block, elements.finish());
    }
};

template <class... Us>
    requires detail::same_elements<Us...>
growing_array(Us&&...) -> growing_array<typename detail::common_element<Us...>::type>;
template <class T> growing_array(slice<T>) -> growing_array<std::remove_const_t<T>>;
template <class T> growing_array(moving_slice<T>) -> growing_array<T>;

} // namespace kit

#endif
