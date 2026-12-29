// Serialization for types of the standard library: vector, array, map, set, unordered_map, unordered_set, optional, variant, monostate, tuple,
// pair, bitset, unique_ptr and std::chrono::duration.
#ifndef KIT_SERIALIZE_STD_HPP
#define KIT_SERIALIZE_STD_HPP

#include "serialize.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace kit {

template <class T, class Allocator> struct codec<std::vector<T, Allocator>> : detail::sequence_codec<T> {
    template <class Out> static void write(Out& out, const std::vector<T, Allocator>& value) { codec::write_sequence(out, value.data(), value.size()); }
    template <class In> static std::vector<T, Allocator> read(In& in)
    {
        const std::size_t count = in.template count<T>();
        std::vector<T, Allocator> result;
        if constexpr (detail::is_same_in_memory<T, In::options>) {
            const slice<const std::byte> bytes = in.raw(count * sizeof(T));
            result.resize(count);
            if (count > 0)
                std::memcpy(result.data(), bytes.data(), bytes.size());
        } else {
            result.reserve(count);
            in.template elements<T>(count, [&](T&& element) { result.push_back(std::move(element)); });
        }
        return result;
    }
};
// 8 values in a byte, the first one in the lowest place.
template <class Allocator> struct codec<std::vector<bool, Allocator>> {
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class Out> static void write(Out& out, const std::vector<bool, Allocator>& value)
    {
        out.count(value.size());
        for (std::size_t begin = 0; begin < value.size(); begin += 8) {
            unsigned byte = 0;
            for (std::size_t i = 0; i < 8 && begin + i < value.size(); ++i)
                byte |= (value[begin + i] ? 1u : 0u) << i;
            out.number(static_cast<std::uint8_t>(byte));
        }
    }
    template <class In> static std::vector<bool, Allocator> read(In& in)
    {
        const std::size_t begin = in.position();
        const std::uint64_t count = in.plain_count();
        const std::uint64_t bytes = count / 8 + (count % 8 != 0 ? 1 : 0);
        if (bytes > in.remaining())
            in.fail(read_error_kind::bad_count, begin);
        in.take_memory(static_cast<std::size_t>(bytes), 1, begin);
        std::vector<bool, Allocator> result;
        result.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < bytes; ++i) {
            const std::size_t position = in.position();
            const unsigned byte = in.template number<std::uint8_t>();
            const unsigned used = i + 1 == bytes && count % 8 != 0 ? static_cast<unsigned>(count % 8) : 8;
            if (byte >> used)
                in.fail(read_error_kind::bad_value, position);
            for (unsigned bit = 0; bit < used; ++bit)
                result.push_back((byte >> bit & 1u) != 0);
        }
        return result;
    }
};

template <class T, std::size_t Count> struct codec<std::array<T, Count>> {
    static constexpr std::size_t smallest() { return Count * detail::smallest_size<T>(); }
    template <class Out> static void write(Out& out, const std::array<T, Count>& value) { out.elements(value.data(), Count); }
    template <class In> static std::array<T, Count> read(In& in)
    {
        if constexpr (Count == 0) {
            return {};
        } else if constexpr (std::is_default_constructible_v<T> && std::is_move_assignable_v<T>) {
            std::array<T, Count> result{};
            for (T& each : result)
                each = in.template read<T>();
            return result;
        } else {
            return [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
                return std::array<T, Count>{(static_cast<void>(Positions), in.template read<T>())...};
            }(std::make_index_sequence<Count>{});
        }
    }
};

namespace detail {

// An estimate of what a node of a tree or of a hash table needs besides its content.
inline constexpr std::size_t node_memory = 4 * sizeof(void*);

template <class Out, class Element> void write_entry(Out& out, const Element& element) { out.write(element); }
template <class Out, class Key, class Value> void write_entry(Out& out, const std::pair<const Key, Value>& element)
{
    out.write(element.first);
    out.write(element.second);
}

// The order in a hash table is accidental. The entries are written in the order of their bytes, so that equal containers give equal bytes.
template <class Out, class Container> void write_unordered(Out& out, const Container& container)
{
    out.count(container.size());
    if constexpr (Out::only_counts) {
        for (const auto& each : container)
            detail::write_entry(out, each);
    } else {
        growing_array<heap_array<std::byte>> entries;
        entries.reserve(container.size());
        for (const auto& each : container) {
            counting_output<Out::options> counter;
            detail::write_entry(counter, each);
            heap_array<std::byte> bytes = heap_array<std::byte>::open(counter.size());
            memory_output<Out::options> memory(bytes.data());
            detail::write_entry(memory, each);
            entries.push_back(std::move(bytes));
        }
        std::sort(entries.begin(), entries.end(), [](const heap_array<std::byte>& a, const heap_array<std::byte>& b) {
            return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
        });
        for (const heap_array<std::byte>& each : entries)
            out.raw(each.data(), each.size());
    }
}
template <class Out, class Container> void write_ordered(Out& out, const Container& container)
{
    out.count(container.size());
    for (const auto& each : container)
        detail::write_entry(out, each);
}

template <class Map> struct map_codec {
    using key = typename Map::key_type;
    using value = typename Map::mapped_type;
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class In> static Map read(In& in)
    {
        const std::size_t count = in.count(detail::sum_of_smallest<key, value>(), sizeof(typename Map::value_type) + node_memory);
        Map result;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t begin = in.position();
            key each = in.template read<key>();
            if (result.find(each) != result.end())
                in.fail(read_error_kind::repeated_key, begin);
            result.emplace_hint(result.end(), std::move(each), in.template read<value>());
        }
        return result;
    }
};
template <class Set> struct set_codec {
    using key = typename Set::key_type;
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class In> static Set read(In& in)
    {
        const std::size_t count = in.template count<key>(sizeof(key) + node_memory);
        Set result;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t begin = in.position();
            result.emplace_hint(result.end(), in.template read<key>());
            if (result.size() != i + 1)
                in.fail(read_error_kind::repeated_key, begin);
        }
        return result;
    }
};
} // namespace detail

template <class Key, class Value, class Less, class Allocator>
struct codec<std::map<Key, Value, Less, Allocator>> : detail::map_codec<std::map<Key, Value, Less, Allocator>> {
    template <class Out> static void write(Out& out, const std::map<Key, Value, Less, Allocator>& value) { detail::write_ordered(out, value); }
};
template <class Key, class Value, class Hash, class Equal, class Allocator>
struct codec<std::unordered_map<Key, Value, Hash, Equal, Allocator>> : detail::map_codec<std::unordered_map<Key, Value, Hash, Equal, Allocator>> {
    template <class Out> static void write(Out& out, const std::unordered_map<Key, Value, Hash, Equal, Allocator>& value)
    {
        detail::write_unordered(out, value);
    }
};
template <class Key, class Less, class Allocator>
struct codec<std::set<Key, Less, Allocator>> : detail::set_codec<std::set<Key, Less, Allocator>> {
    template <class Out> static void write(Out& out, const std::set<Key, Less, Allocator>& value) { detail::write_ordered(out, value); }
};
template <class Key, class Hash, class Equal, class Allocator>
struct codec<std::unordered_set<Key, Hash, Equal, Allocator>> : detail::set_codec<std::unordered_set<Key, Hash, Equal, Allocator>> {
    template <class Out> static void write(Out& out, const std::unordered_set<Key, Hash, Equal, Allocator>& value)
    {
        detail::write_unordered(out, value);
    }
};

template <class T> struct codec<std::optional<T>> : detail::optional_codec<std::optional<T>, T> {};
/// Like an optional: a byte 0 or 1, and then the object. This is the way to store trees.
template <class T> struct codec<std::unique_ptr<T>> : detail::optional_codec<std::unique_ptr<T>, T> {
    template <class In> static std::unique_ptr<T> read(In& in)
    {
        const std::size_t begin = in.position();
        if (!in.template read<bool>())
            return nullptr;
        in.take_memory(1, sizeof(T), begin);
        return std::unique_ptr<T>(new T(in.template read<T>()));
    }
};

template <> struct codec<std::monostate> {
    static constexpr std::size_t smallest() noexcept { return 0; }
    template <class Out> static void write(Out&, std::monostate) {}
    template <class In> static std::monostate read(In&) { return {}; }
};
/// The number of the alternative has 4 bytes here, and 1 byte for kit::variant.
template <class... Ts> struct codec<std::variant<Ts...>> {
    static constexpr std::size_t smallest() noexcept { return 4; }
    template <class Out> static void write(Out& out, const std::variant<Ts...>& value)
    {
        if (value.valueless_by_exception())
            throw write_error("kit: a variant without a value cannot be written");
        out.number(static_cast<std::uint32_t>(value.index()));
        std::visit([&](const auto& alternative) { out.write(alternative); }, value);
    }
    template <class In> static std::variant<Ts...> read(In& in)
    {
        const std::size_t begin = in.position();
        const std::uint32_t chosen = in.template number<std::uint32_t>();
        if (chosen >= sizeof...(Ts))
            in.fail(read_error_kind::bad_alternative, begin);
        return detail::with_position<0, sizeof...(Ts)>(chosen, [&](auto position) {
            return std::variant<Ts...>(std::in_place_index<position>, in.template read<type_at<position, type_list<Ts...>>>());
        });
    }
};
template <class... Ts> struct codec<std::tuple<Ts...>> {
    static constexpr std::size_t smallest() { return detail::sum_of_smallest<Ts...>(); }
    template <class Out> static void write(Out& out, const std::tuple<Ts...>& value)
    {
        std::apply([&](const auto&... each) { (out.write(each), ...); }, value);
    }
    template <class In> static std::tuple<Ts...> read(In& in)
    {
        static_cast<void>(in);
        return std::tuple<Ts...>{in.template read<Ts>()...};
    }
};
template <class First, class Second> struct codec<std::pair<First, Second>> {
    static constexpr std::size_t smallest() { return detail::sum_of_smallest<std::remove_const_t<First>, std::remove_const_t<Second>>(); }
    template <class Out> static void write(Out& out, const std::pair<First, Second>& value)
    {
        out.write(value.first);
        out.write(value.second);
    }
    template <class In> static std::pair<First, Second> read(In& in)
    {
        return std::pair<First, Second>{in.template read<std::remove_const_t<First>>(), in.template read<std::remove_const_t<Second>>()};
    }
};
template <std::size_t Count> struct codec<std::bitset<Count>> : detail::bits_codec<Count> {
    template <class Out> static void write(Out& out, const std::bitset<Count>& value) { codec::write_bits(out, value); }
    template <class In> static std::bitset<Count> read(In& in)
    {
        std::bitset<Count> result;
        codec::read_bits(in, result);
        return result;
    }
};
/// The number of units. The unit itself is not stored.
template <class Number, class Unit> struct codec<std::chrono::duration<Number, Unit>> {
    static constexpr std::size_t smallest() { return detail::smallest_size<Number>(); }
    template <class Out> static void write(Out& out, const std::chrono::duration<Number, Unit>& value) { out.write(value.count()); }
    template <class In> static std::chrono::duration<Number, Unit> read(In& in)
    {
        return std::chrono::duration<Number, Unit>(in.template read<Number>());
    }
};

} // namespace kit

#endif
