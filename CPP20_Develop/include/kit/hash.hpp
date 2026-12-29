// std::hash for the types of this library: text_view, fixed_text, nothing, tuple, optional, compact_optional, variant, sparse_record, and
// strong types with the tag `hashable`. It exists if all content has a hash.
//
// Equal objects have equal hashes. A text has the hash of a std::string with the same characters, an optional that of its value.
#ifndef KIT_HASH_HPP
#define KIT_HASH_HPP

#include "forward.hpp"
#include "strong.hpp"
#include "types.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <type_traits>

namespace kit::detail {

template <class T>
concept has_hash = requires(const T& value) {
    { std::hash<std::remove_cv_t<T>>{}(value) } -> std::convertible_to<std::size_t>;
};
template <class T> std::size_t hash_of(const T& value) { return std::hash<T>{}(value); }

// Mixes one more number into a hash. The order counts.
constexpr std::size_t mix(std::size_t hash, std::size_t next) noexcept
{
    std::uint64_t x = (static_cast<std::uint64_t>(hash) ^ 0x9e3779b97f4a7c15u) * 0xbf58476d1ce4e5b9u + next;
    x ^= x >> 31;
    x *= 0x94d049bb133111ebu;
    x ^= x >> 29;
    return static_cast<std::size_t>(x);
}
struct text_hash {
    using is_transparent = void; // for searches with another kind of text
    std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view>{}(text); }
};
template <class T> struct content_hash;
template <class T>
    requires(is_optional<T> && has_hash<typename T::value_type>)
struct content_hash<T> {
    std::size_t operator()(const T& value) const { return value.has_value() ? detail::hash_of(*value) : 0x6e6f6e65u; }
};

} // namespace kit::detail

template <> struct std::hash<kit::text_view> : kit::detail::text_hash {};
template <std::size_t Capacity> struct std::hash<kit::fixed_text<Capacity>> : kit::detail::text_hash {};

template <> struct std::hash<kit::nothing> {
    std::size_t operator()(const kit::nothing&) const noexcept { return 0; }
};

template <class... Ts>
    requires(kit::detail::all<kit::detail::has_hash<std::remove_cvref_t<Ts>>...>)
struct std::hash<kit::tuple<Ts...>> {
    std::size_t operator()(const kit::tuple<Ts...>& value) const
    {
        std::size_t result = sizeof...(Ts);
        [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
            kit::detail::run({(result = kit::detail::mix(result, kit::detail::hash_of(value.template raw<Positions>())), true)..., true});
        }(std::index_sequence_for<Ts...>{});
        return result;
    }
};

template <class T>
    requires kit::detail::has_hash<std::remove_cvref_t<T>>
struct std::hash<kit::optional<T>> : kit::detail::content_hash<kit::optional<T>> {};
template <class T, class Rule>
    requires kit::detail::has_hash<T>
struct std::hash<kit::compact_optional<T, Rule>> : kit::detail::content_hash<kit::compact_optional<T, Rule>> {};

template <class... Ts>
    requires(kit::detail::all<kit::detail::has_hash<Ts>...>)
struct std::hash<kit::variant<Ts...>> {
    std::size_t operator()(const kit::variant<Ts...>& value) const
    {
        if (value.is_valueless())
            return static_cast<std::size_t>(-1);
        return kit::detail::with_position<0, sizeof...(Ts)>(
            value.position(), [&](auto position) { return kit::detail::mix(position, kit::detail::hash_of(value.template raw<position>())); });
    }
};

template <class... Ts>
    requires(kit::detail::all<kit::detail::has_hash<Ts>...>)
struct std::hash<kit::sparse_record<Ts...>> {
    std::size_t operator()(const kit::sparse_record<Ts...>& value) const
    {
        std::size_t result = 0;
        value.for_each_with_position(
            [&](auto position, const auto& each) { result = kit::detail::mix(kit::detail::mix(result, position), kit::detail::hash_of(each)); });
        return result;
    }
};

template <class T>
    requires(kit::has_tag<T, kit::hashable> && kit::detail::has_hash<typename T::stored_type>)
struct std::hash<T> {
    std::size_t operator()(const T& value) const { return kit::detail::hash_of(value.value()); }
};

#endif
