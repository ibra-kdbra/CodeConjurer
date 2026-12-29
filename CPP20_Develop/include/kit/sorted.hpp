// sorted_set<T, Less>: values in one sorted block, each only once. For sets that are built once and searched often.
// sorted_view<T, Less>: the same searches in sorted memory of others.
//
// Two values are equal if neither comes before the other. The searches take every type that Less can compare with T, for example a
// std::string_view in a set of std::string.
#ifndef KIT_SORTED_HPP
#define KIT_SORTED_HPP

#include "array.hpp"
#include "check.hpp"
#include "forward.hpp"
#include "optional.hpp"
#include "slice.hpp"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <functional>
#include <type_traits>
#include <utility>

namespace kit {

template <class T, class Less = std::less<>> class sorted_view;
template <class T, class Less = std::less<>> class sorted_set;

namespace detail {

template <class Less, class T, class Key>
concept orders = requires(const Less& less, const T& value, const Key& key) {
    { std::invoke(less, value, key) } -> std::convertible_to<bool>;
    { std::invoke(less, key, value) } -> std::convertible_to<bool>;
};

template <class T, class Less> constexpr bool is_strictly_sorted(slice<const T> values, const Less& less)
{
    for (std::size_t i = 1; i < values.size(); ++i)
        if (!static_cast<bool>(std::invoke(less, values.data()[i - 1], values.data()[i])))
            return false;
    return true;
}

// The searches. Self has all() and order().
template <class Self, class T, class Less> class sorted_searches {
    constexpr const Self& self() const noexcept { return static_cast<const Self&>(*this); }

public:
    using value_type = T;
    using iterator = const T*;
    using const_iterator = const T*;

    constexpr std::size_t size() const noexcept { return self().all().size(); }
    constexpr bool empty() const noexcept { return size() == 0; }
    constexpr const T* data() const noexcept { return self().all().data(); }
    constexpr const T* begin() const noexcept { return self().all().begin(); }
    constexpr const T* end() const noexcept { return self().all().end(); }
    /// The value at this position of the order. Contract: position < size(). `at` throws std::out_of_range instead.
    constexpr const T& operator[](std::size_t position) const { return self().all()[position]; }
    constexpr const T& at(std::size_t position) const { return self().all().at(position); }

    /// The position of the first value that does not come before the key, or size(). Logarithmic time, as for all searches.
    template <class Key>
        requires orders<Less, T, Key>
    constexpr std::size_t lower_position(const Key& key) const
    {
        const T* const values = data();
        std::size_t first = 0;
        std::size_t last = size();
        while (first < last) {
            const std::size_t middle = first + (last - first) / 2;
            if (static_cast<bool>(std::invoke(self().order(), values[middle], key)))
                first = middle + 1;
            else
                last = middle;
        }
        return first;
    }
    /// The position of the value that is equal to the key, or nothing.
    template <class Key>
        requires orders<Less, T, Key>
    constexpr optional<std::size_t> position_of(const Key& key) const
    {
        const std::size_t position = lower_position(key);
        if (position == size() || static_cast<bool>(std::invoke(self().order(), key, data()[position])))
            return none;
        return position;
    }
    /// The value that is equal to the key, or nothing.
    template <class Key>
        requires orders<Less, T, Key>
    constexpr optional<const T&> find(const Key& key) const
    {
        const auto position = position_of(key);
        if (!position)
            return none;
        return data()[*position];
    }
    template <class Key>
        requires orders<Less, T, Key>
    constexpr bool contains(const Key& key) const
    {
        return position_of(key).has_value();
    }
};

} // namespace detail

/// A view of sorted memory. It does not own the values.
template <class T, class Less> class sorted_view : public detail::sorted_searches<sorted_view<T, Less>, T, Less> {
    slice<const T> values_;
    [[no_unique_address]] Less less_ = Less();

public:
    constexpr sorted_view()
        requires std::is_default_constructible_v<Less>
    = default;
    /// Contract: the values are sorted by `less`, and none is there twice. This is checked in debug builds, in linear time.
    constexpr explicit sorted_view(slice<const T> values, Less less = Less()) : values_(values), less_(std::move(less))
    {
        KIT_EXPECT(detail::is_strictly_sorted(values_, less_), "the values of a sorted_view must be sorted and different");
    }
    constexpr slice<const T> all() const noexcept { return values_; }
    constexpr const Less& order() const noexcept { return less_; }

    // For the library: a view of values that are known to be sorted.
    struct sorted_mark {};
    constexpr sorted_view(sorted_mark, slice<const T> values, const Less& less) : values_(values), less_(less) {}
};
template <class Range> sorted_view(const Range&) -> sorted_view<std::ranges::range_value_t<Range>>;

/// Where a value is after `insert`, and whether it was added.
struct insert_result {
    std::size_t position;
    bool is_new;
};

/// The sorted set. Compared with std::set: one block instead of one node for each value, positions, and searches that go through less memory.
/// But inserting and removing move all values behind, so they take linear time, and values can only be read.
///
/// Exceptions: if an element or the order throws, the set is unchanged if T can be copied, or can be moved without an exception. Otherwise
/// it can be empty afterwards.
template <class T, class Less> class sorted_set : public detail::sorted_searches<sorted_set<T, Less>, T, Less> {
    growing_array<T> values_;
    [[no_unique_address]] Less less_ = Less();

    static constexpr bool safe_moves = std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>;
    static constexpr bool can_copy = std::is_copy_constructible_v<T>;

    template <class A, class B> constexpr bool before(const A& a, const B& b) const { return static_cast<bool>(std::invoke(less_, a, b)); }

    // Calls change(). If it fails half way, the values may be out of order.
    template <class Change> constexpr void or_empty(Change&& change)
    {
        try {
            change();
        } catch (...) {
            values_.clear();
            throw;
        }
    }

    // Replaces `removed` values at a position by the new value, if there is one.
    constexpr void change_at(std::size_t position, std::size_t removed, T* added)
    {
        const moving_slice<T> source(added, added ? 1 : 0);
        if constexpr (safe_moves) {
            values_.splice(position, removed, source); // can only fail while allocating, and then nothing was changed
        } else if constexpr (can_copy) {
            growing_array<T> next;
            const std::size_t size = values_.size() - removed + source.size();
            next.reserve(size > values_.capacity() ? size + size / 2 : values_.capacity());
            next.append(std::as_const(values_).all().first(position));
            next.append(source);
            next.append(std::as_const(values_).all().without_first(position + removed));
            values_.swap(next);
        } else {
            or_empty([&] { values_.splice(position, removed, source); });
        }
    }
    constexpr insert_result insert_value(T& value)
    {
        // Values often come in their order.
        std::size_t position = values_.size();
        if (position > 0 && !before(values_.back(), value)) {
            position = this->lower_position(value);
            if (!before(value, values_[position]))
                return {position, false};
        }
        change_at(position, 0, std::addressof(value));
        return {position, true};
    }

    // Sorts the values and removes the equal ones. The first of several equal values stays.
    static constexpr void sort_values(growing_array<T>& values, const Less& less)
    {
        if (detail::is_strictly_sorted(std::as_const(values).all(), less))
            return;
        const auto before = [&](const T& a, const T& b) { return static_cast<bool>(std::invoke(less, a, b)); };
        if constexpr (alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__ && std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>) {
            std::stable_sort(values.begin(), values.end(), before);
            T* const end = std::unique(values.begin(), values.end(), [&](const T& a, const T& b) { return !before(a, b); });
            const std::size_t count = static_cast<std::size_t>(end - values.begin());
            values.remove(count, values.size() - count);
        } else {
            // Sorts addresses. The memory that std::stable_sort takes is not aligned for types with a strict alignment (libstdc++), and
            // moves that can throw are better made only once.
            growing_array<T*> places;
            places.reserve(values.size());
            for (T& each : values)
                places.push_back(std::addressof(each));
            std::stable_sort(places.begin(), places.end(), [&](const T* a, const T* b) { return before(*a, *b); });
            T** const end = std::unique(places.begin(), places.end(), [&](const T* a, const T* b) { return !before(*a, *b); });
            growing_array<T> next;
            next.reserve(static_cast<std::size_t>(end - places.begin()));
            for (T** each = places.begin(); each != end; ++each)
                next.push_back(std::move(**each));
            values.swap(next);
        }
    }

    // Adds other sorted values. Own values stay if equal ones come. T may be const for values that are copied.
    template <class Take> constexpr void merge_values(slice<const T> others, Take&& take)
    {
        if (others.empty())
            return;
        const auto fill = [&](growing_array<T>& next, auto&& keep) {
            next.reserve(values_.size() + others.size());
            std::size_t own = 0;
            std::size_t other = 0;
            while (own < values_.size() && other < others.size()) {
                if (before(values_[own], others[other])) {
                    keep(next, values_[own++]);
                } else if (before(others[other], values_[own])) {
                    take(next, other++);
                } else {
                    keep(next, values_[own++]);
                    ++other;
                }
            }
            while (own < values_.size())
                keep(next, values_[own++]);
            while (other < others.size())
                take(next, other++);
        };
        growing_array<T> next;
        if constexpr (can_copy && !(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_invocable_v<const Less&, const T&, const T&> &&
                                    std::is_nothrow_copy_constructible_v<T>)) {
            // Something can fail, so the own values are copied and stay until everything is complete.
            fill(next, [](growing_array<T>& target, const T& value) { target.push_back(value); });
        } else {
            or_empty([&] { fill(next, [](growing_array<T>& target, T& value) { target.push_back(std::move(value)); }); });
        }
        values_.swap(next);
    }

    // One argument that is a slice, a container or this type is no value.
    template <class... Us> static constexpr bool are_values = detail::are_values<sorted_set, T, Us...>;

public:
    /// Nothing is in the set. Allocates nothing.
    constexpr sorted_set()
        requires std::is_default_constructible_v<Less>
    = default;
    constexpr explicit sorted_set(Less less) : less_(std::move(less)) {}

    /// From values in any order. Of equal ones the first stays. n * log(n) comparisons, or n if they are already sorted.
    template <class... Us>
        requires(are_values<Us...> && std::is_default_constructible_v<Less> && !(sizeof...(Us) == 1 && (std::same_as<std::remove_cvref_t<Us>, Less> && ...)))
    explicit sorted_set(Us&&... values) : values_(T(std::forward<Us>(values))...)
    {
        sort_values(values_, less_);
    }
    explicit sorted_set(slice<const T> values, Less less = Less())
        requires can_copy
        : values_(values), less_(std::move(less))
    {
        sort_values(values_, less_);
    }
    explicit sorted_set(moving_slice<T> values, Less less = Less()) : values_(values), less_(std::move(less)) { sort_values(values_, less_); }
    /// Takes the memory of this array.
    static sorted_set from(growing_array<T>&& values, Less less = Less())
    {
        sorted_set result(std::move(less));
        result.values_ = std::move(values);
        sort_values(result.values_, result.less_);
        return result;
    }

    constexpr sorted_set(const sorted_set&)
        requires can_copy
    = default;
    constexpr sorted_set(sorted_set&&) = default;
    constexpr sorted_set& operator=(const sorted_set& other)
        requires can_copy
    {
        if (this != std::addressof(other)) {
            sorted_set copy(other);
            swap(*this, copy);
        }
        return *this;
    }
    constexpr sorted_set& operator=(sorted_set&&) = default;

    // ---- adding ----

    /// Adds the value if no equal one is there. Linear time, or constant time on average behind the last value.
    constexpr insert_result insert(const T& value)
        requires can_copy
    {
        T copy(value); // it can be a value of this set
        return insert_value(copy);
    }
    constexpr insert_result insert(T&& value) { return insert_value(value); }
    /// Adds several values in any order. n * log(n) comparisons for n new values, and linear time for the set.
    void insert_many(slice<const T> values)
        requires can_copy
    {
        merge(sorted_set(values, less_));
    }
    void insert_many(moving_slice<T> values) { merge(sorted_set(values, less_)); }

    /// Adds all values of another set with the same order that are not there yet. Linear time in both.
    constexpr void merge(const sorted_set& other)
        requires can_copy
    {
        if (this == std::addressof(other))
            return;
        const slice<const T> others = other.all();
        merge_values(others, [&](growing_array<T>& next, std::size_t position) { next.push_back(others[position]); });
    }
    /// The same, but the values move. The other set is empty afterwards.
    constexpr void merge(sorted_set&& other)
    {
        if (this == std::addressof(other))
            return;
        if (values_.empty()) {
            values_.swap(other.values_);
            return;
        }
        growing_array<T> others(std::move(other.values_));
        merge_values(std::as_const(others).all(),
                     [&](growing_array<T>& next, std::size_t position) { next.push_back(std::move(others[position])); });
    }
    /// A new set with the values of both. The values of the first one stay if both have equal ones.
    friend constexpr sorted_set merged(const sorted_set& a, const sorted_set& b)
        requires can_copy
    {
        sorted_set result(a);
        result.merge(b);
        return result;
    }

    // ---- removing ----

    /// Removes the value that is equal to the key. Returns whether there was one.
    template <class Key>
        requires detail::orders<Less, T, Key>
    constexpr bool erase(const Key& key)
    {
        const auto position = this->position_of(key);
        if (!position)
            return false;
        change_at(*position, 1, nullptr);
        return true;
    }
    /// Removes the value at this position. Contract: position < size().
    constexpr void erase_at(std::size_t position)
    {
        KIT_EXPECT(position < values_.size(), "the position is outside of the set");
        change_at(position, 1, nullptr);
    }
    constexpr void clear() noexcept { values_.clear(); }

    // ---- memory and access ----

    constexpr std::size_t capacity() const noexcept { return values_.capacity(); }
    constexpr void reserve(std::size_t count) { values_.reserve(count); }
    constexpr void shrink_to_fit() { values_.shrink_to_fit(); }
    /// The values in their order.
    constexpr slice<const T> all() const noexcept { return values_.all(); }
    constexpr const Less& order() const noexcept { return less_; }
    /// A view with the same searches. It is valid until the set changes.
    constexpr sorted_view<T, Less> view() const { return sorted_view<T, Less>(typename sorted_view<T, Less>::sorted_mark{}, all(), less_); }
    constexpr operator sorted_view<T, Less>() const { return view(); }
    /// The array of the values. The set is empty afterwards.
    constexpr growing_array<T> release() noexcept { return std::move(values_); }

    friend constexpr void swap(sorted_set& a, sorted_set& b) noexcept(std::is_nothrow_swappable_v<Less>)
    {
        a.values_.swap(b.values_);
        if constexpr (!std::is_empty_v<Less>) {
            using std::swap;
            swap(a.less_, b.less_);
        }
    }
    /// The same count and equal values, by `==` of the values.
    friend constexpr bool operator==(const sorted_set& a, const sorted_set& b)
        requires std::equality_comparable<T>
    {
        return a.all() == b.all();
    }
};

template <class... Us>
    requires detail::same_elements<Us...>
sorted_set(Us&&...) -> sorted_set<typename detail::common_element<Us...>::type>;
template <class T> sorted_set(slice<T>) -> sorted_set<std::remove_const_t<T>>;
template <class T, class Less> sorted_set(slice<T>, Less) -> sorted_set<std::remove_const_t<T>, Less>;

} // namespace kit

template <class T, class Less> inline constexpr bool std::ranges::enable_borrowed_range<kit::sorted_view<T, Less>> = true;

#endif
