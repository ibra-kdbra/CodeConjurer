// sparse_record<Ts...>: a list of types of which each object stores any subset, each type at most once.
//
// For many objects with many properties that are rarely used. The object holds one address and one bit for each type.
#ifndef KIT_RECORD_HPP
#define KIT_RECORD_HPP

#include "bits.hpp"
#include "detail/invoke.hpp"
#include "forward.hpp"
#include "optional.hpp"
#include "types.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace kit {

template <class... Ts> class sparse_record {
    using list = type_list<Ts...>;
    static constexpr std::size_t count = sizeof...(Ts);
    static_assert(detail::all<(std::is_object_v<Ts> && !std::is_const_v<Ts> && !std::is_array_v<Ts> && std::is_nothrow_destructible_v<Ts>)...>,
                  "sparse_record: every type must be a type of objects without const");
    static_assert(detail::all<(times_in<Ts>(list{}) == 1)...>, "sparse_record: a type can be in the list only once");

    static constexpr std::array<std::size_t, count> sizes{sizeof(Ts)...};
    static constexpr std::array<std::size_t, count> alignments{alignof(Ts)...};

    // The values lie in the block in the order of their alignment, the strictest first. As every size is a multiple of the
    // alignment, there are no gaps, and the size of the block is the sum of the sizes.
    static constexpr std::array<std::size_t, count> order = [] {
        std::array<std::size_t, count> result{};
        for (std::size_t i = 0; i < count; ++i) {
            std::size_t place = i;
            for (; place > 0 && alignments[result[place - 1]] < alignments[i]; --place)
                result[place] = result[place - 1];
            result[place] = i;
        }
        return result;
    }();

    std::byte* block_ = nullptr;
    bit_set<count> exists_;

    struct layout {
        std::array<std::size_t, count> offset{};
        std::size_t size = 0;
        std::size_t alignment = 1;
    };
    static constexpr layout arrange(const bit_set<count>& exists) noexcept
    {
        layout result;
        for (std::size_t position : order)
            if (exists.test(position)) {
                if (result.size == 0)
                    result.alignment = alignments[position];
                result.offset[position] = result.size;
                result.size += sizes[position];
            }
        return result;
    }
    static std::size_t offset_of(const bit_set<count>& exists, std::size_t wanted) noexcept
    {
        std::size_t offset = 0;
        for (std::size_t position : order) {
            if (position == wanted)
                break;
            if (exists.test(position))
                offset += sizes[position];
        }
        return offset;
    }
    static std::byte* allocate(const layout& plan) { return static_cast<std::byte*>(::operator new(plan.size, std::align_val_t{plan.alignment})); }
    static void release(std::byte* block, const layout& plan) noexcept { ::operator delete(block, std::align_val_t{plan.alignment}); }

    template <std::size_t Position> type_at<Position, list>& at_offset(std::size_t offset) const noexcept
    {
        return *std::launder(reinterpret_cast<type_at<Position, list>*>(block_ + offset));
    }

    // Calls action(position_constant) for each bit that is set, in the order of the list.
    template <class Action> static void for_each_bit(const bit_set<count>& bits, Action&& action)
    {
        if constexpr (count > 0)
            for (std::size_t i = bits.next(0); i != count; i = bits.next(i + 1))
                detail::with_position<0, count>(i, action);
    }

    // When a value of this position moves to a new block: first the types that are copied because moving them can fail, then those that can fail
    // and cannot be copied, at last those that are moved for sure. So nothing has left the old block yet when a copy fails.
    template <std::size_t Position> static constexpr int turn = std::is_nothrow_move_constructible_v<type_at<Position, list>> ? 2
                                                              : std::is_copy_constructible_v<type_at<Position, list>>         ? 0
                                                                                                                              : 1;

    // Makes the values one after the other, in the order of the list or of their turns. If one of them fails, those that are complete are
    // destroyed again.
    template <bool InTurns = false, class Make> void fill(const bit_set<count>& wanted, Make&& make)
    {
        if (wanted.none())
            return;
        const layout plan = arrange(wanted);
        block_ = allocate(plan);
        try {
            const auto make_one = [&](auto position) {
                make(position, static_cast<void*>(block_ + plan.offset[position]));
                exists_.set(position);
            };
            if constexpr (InTurns)
                for (int now = 0; now < 3; ++now)
                    for_each_bit(wanted, [&](auto position) {
                        if (turn<position> == now)
                            make_one(position);
                    });
            else
                for_each_bit(wanted, make_one);
        } catch (...) {
            // The places of the complete values depend on all that were planned.
            for_each_bit(exists_, [&](auto position) { std::destroy_at(std::addressof(this->template at_offset<position>(plan.offset[position]))); });
            release(block_, plan);
            block_ = nullptr;
            exists_.clear();
            throw;
        }
    }

    struct made {};
    template <class Make> sparse_record(made, const bit_set<count>& wanted, Make&& make) { fill(wanted, std::forward<Make>(make)); }

public:
    using types = list;

    /// Stores nothing and allocates nothing.
    sparse_record() noexcept = default;

    /// Stores these values, in any order. Each type must be in the list, and none can come twice.
    template <class... Us>
        requires(sizeof...(Us) > 0 && detail::all<contains<std::remove_cvref_t<Us>>(list{})...>)
    explicit sparse_record(Us&&... values)
    {
        static_assert(detail::all<(times_in<std::remove_cvref_t<Us>>(type_list<std::remove_cvref_t<Us>...>{}) == 1)...>,
                      "sparse_record: two values of the same type");
        bit_set<count> wanted;
        detail::run({(wanted.set(position_of<std::remove_cvref_t<Us>>(list{})), true)..., true});
        tuple_of_references<Us...> sources{std::addressof(values)...};
        fill(wanted, [&](auto position, void* place) {
            using type = type_at<position, list>;
            constexpr std::size_t which = position_of<type>(type_list<std::remove_cvref_t<Us>...>{});
            if constexpr (which != not_found) {
                using source = type_at<which, type_list<Us...>>;
                ::new (place) type(static_cast<source&&>(*static_cast<std::remove_reference_t<source>*>(sources.template get<which>())));
            }
        });
    }

    /// Stores for each position I with `exists(position_constant<I>{})` the value `make(position_constant<I>{})`.
    /// If making one throws, nothing is left behind.
    template <class Exists, class Make> static sparse_record build(Exists&& exists, Make&& make)
    {
        bit_set<count> wanted;
        [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
            detail::run({(wanted.set(Positions, static_cast<bool>(exists(position_constant<Positions>{}))), true)..., true});
        }(std::make_index_sequence<count>{});
        return sparse_record(made{}, wanted, [&](auto position, void* place) { ::new (place) type_at<position, list>(make(position)); });
    }

    sparse_record(const sparse_record& other)
        requires(detail::all<std::is_copy_constructible_v<Ts>...>)
        : sparse_record(made{}, other.exists_, [&](auto position, void* place) { ::new (place) type_at<position, list>(other.template raw<position>()); })
    {
    }
    /// Takes the block. The other record is empty afterwards.
    sparse_record(sparse_record&& other) noexcept : block_(std::exchange(other.block_, nullptr)), exists_(std::exchange(other.exists_, {})) {}
    /// If copying fails, nothing changes.
    sparse_record& operator=(const sparse_record& other)
        requires(detail::all<std::is_copy_constructible_v<Ts>...>)
    {
        if (this != std::addressof(other))
            *this = sparse_record(other);
        return *this;
    }
    /// The old values end at last, because the other record may belong to one of them.
    sparse_record& operator=(sparse_record&& other) noexcept
    {
        sparse_record moved(std::move(other));
        std::swap(block_, moved.block_);
        std::swap(exists_, moved.exists_);
        return *this;
    }
    ~sparse_record() { clear(); }

    /// Removes all values.
    void clear() noexcept
    {
        if (!block_)
            return;
        const layout plan = arrange(exists_);
        for_each_bit(exists_, [&](auto position) { std::destroy_at(std::addressof(this->template at_offset<position>(plan.offset[position]))); });
        release(block_, plan);
        block_ = nullptr;
        exists_.clear();
    }

    /// Adds the value, or replaces the one of this type, which is made from the arguments. The other values move to a new block (if a type can
    /// throw when it is moved, they are copied if possible). An exception while making the new value changes nothing.
    template <class T, class... Arguments>
        requires(contains<T>(list{}) && std::is_constructible_v<T, Arguments...>)
    T& emplace(Arguments&&... arguments)
    {
        constexpr std::size_t added = position_of<T>(list{});
        T value(std::forward<Arguments>(arguments)...);
        rebuild(exists_with(added), [&](auto position, void* place) {
            if constexpr (position == added)
                ::new (place) T(std::move(value));
            else
                ::new (place) type_at<position, list>(std::move_if_noexcept(this->template raw<position>()));
        });
        return raw<added>();
    }
    /// The same with a value.
    template <class U>
        requires(contains<std::remove_cvref_t<U>>(list{}))
    void set(U&& value)
    {
        emplace<std::remove_cvref_t<U>>(std::forward<U>(value));
    }
    /// Removes the value of this type. Returns whether there was one.
    template <class T>
        requires(contains<T>(list{}))
    bool remove()
    {
        constexpr std::size_t removed = position_of<T>(list{});
        if (!exists_.test(removed))
            return false;
        bit_set<count> rest = exists_;
        rest.clear(removed);
        rebuild(rest, [&](auto position, void* place) { ::new (place) type_at<position, list>(std::move_if_noexcept(this->template raw<position>())); });
        return true;
    }

    /// A new record: this one with another value, or without this type.
    template <class U>
        requires(contains<std::remove_cvref_t<U>>(list{}))
    sparse_record with(U&& value) const&
    {
        sparse_record result(*this);
        result.set(std::forward<U>(value));
        return result;
    }
    template <class U>
        requires(contains<std::remove_cvref_t<U>>(list{}))
    sparse_record with(U&& value) &&
    {
        set(std::forward<U>(value));
        return std::move(*this);
    }
    template <class T> sparse_record without() const&
    {
        sparse_record result(*this);
        result.template remove<T>();
        return result;
    }
    template <class T> sparse_record without() &&
    {
        remove<T>();
        return std::move(*this);
    }

    /// Is there a value of this type, or at this position of the list?
    template <class T>
        requires(contains<T>(list{}))
    bool has() const noexcept
    {
        return exists_.test(position_of<T>(list{}));
    }
    template <std::size_t Position>
        requires(Position < count)
    bool has() const noexcept
    {
        return exists_.test(Position);
    }

    /// The value of this type, or at this position of the list. The result is empty if there is none.
    template <std::size_t Position>
        requires(Position < count)
    optional<type_at<Position, list>&> get() noexcept
    {
        if (!exists_.test(Position))
            return none;
        return raw<Position>();
    }
    template <std::size_t Position>
        requires(Position < count)
    optional<const type_at<Position, list>&> get() const noexcept
    {
        if (!exists_.test(Position))
            return none;
        return raw<Position>();
    }
    template <class T>
        requires(contains<T>(list{}))
    optional<T&> get() noexcept
    {
        return get<position_of<T>(list{})>();
    }
    template <class T>
        requires(contains<T>(list{}))
    optional<const T&> get() const noexcept
    {
        return get<position_of<T>(list{})>();
    }

    /// Calls `action(value)` for each value that is there, in the order of the list.
    template <class Action> void for_each(Action&& action)
    {
        for_each_with_position([&](auto, auto& value) { detail::invoke(action, value); });
    }
    template <class Action> void for_each(Action&& action) const
    {
        for_each_with_position([&](auto, const auto& value) { detail::invoke(action, value); });
    }
    /// Calls `action(position, value)`. The position is a position_constant.
    template <class Action> void for_each_with_position(Action&& action)
    {
        const layout plan = arrange(exists_);
        for_each_bit(exists_, [&](auto position) { detail::invoke(action, position, this->template at_offset<position>(plan.offset[position])); });
    }
    template <class Action> void for_each_with_position(Action&& action) const
    {
        const layout plan = arrange(exists_);
        for_each_bit(exists_, [&](auto position) {
            const auto& value = this->template at_offset<position>(plan.offset[position]);
            detail::invoke(action, position, value);
        });
    }

    /// The number of values.
    std::size_t size() const noexcept { return exists_.count(); }
    bool empty() const noexcept { return block_ == nullptr; }
    /// One bit for each type of the list.
    const bit_set<count>& existing() const noexcept { return exists_; }
    /// The number of bytes in the block: the sum of the sizes of the values.
    std::size_t block_size() const noexcept { return arrange(exists_).size; }

    friend void swap(sparse_record& a, sparse_record& b) noexcept
    {
        std::swap(a.block_, b.block_);
        std::swap(a.exists_, b.exists_);
    }

private:
    template <class... Us> struct tuple_of_references {
        const void* address[sizeof...(Us)];
        template <class... Pointers> explicit tuple_of_references(Pointers*... pointers) : address{static_cast<const void*>(pointers)...} {}
        template <std::size_t Position> void* get() const noexcept { return const_cast<void*>(address[Position]); }
    };

    template <std::size_t Position> type_at<Position, list>& raw() noexcept { return at_offset<Position>(offset_of(exists_, Position)); }
    template <std::size_t Position> const type_at<Position, list>& raw() const noexcept { return at_offset<Position>(offset_of(exists_, Position)); }

    bit_set<count> exists_with(std::size_t position) const noexcept
    {
        bit_set<count> result = exists_;
        result.set(position);
        return result;
    }
    template <class Make> void rebuild(const bit_set<count>& wanted, Make&& make)
    {
        sparse_record next;
        next.template fill<true>(wanted, std::forward<Make>(make));
        swap(*this, next);
    }
};

} // namespace kit

#endif
