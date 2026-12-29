// Declarations of all types, for headers that only name them.
#ifndef KIT_FORWARD_HPP
#define KIT_FORWARD_HPP

#include <cstddef>

namespace kit {

template <class T> class slice;
template <class T> class moving_slice;
template <class T, std::size_t Count> class fixed_array;
template <class T> class heap_array;
template <class T> class growing_array;
template <class T, class Less> class sorted_view;
template <class T, class Less> class sorted_set;

template <class... Ts> struct type_list;
template <class T, T... Values> struct number_list;

template <class T> class generator;

class text_view;
template <std::size_t Capacity> class fixed_text;
template <class... Parts> class text_sum;
template <class Range> class text_list;

template <class Self, class T, class... Tags> class strong;

struct nothing;
struct none_t;
template <class T> class optional;
template <class T, class Rule> class compact_optional;
template <class... Ts> class tuple;
template <class... Ts> class variant;
template <std::size_t Count> class bit_set;
template <class... Ts> class sparse_record;

template <class... Arguments> class signal;

namespace detail {
template <class T> inline constexpr bool is_optional = false;
template <class T> inline constexpr bool is_optional<optional<T>> = true;
template <class T, class Rule> inline constexpr bool is_optional<compact_optional<T, Rule>> = true;
template <class E> struct enum_text; // in enums.hpp, for the headers that write enumerations
} // namespace detail

} // namespace kit

#endif
