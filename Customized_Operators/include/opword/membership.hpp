// opword/membership.hpp: is a value contained in something?
//
//     v <in> c             c is a text, a container, an array or any range
//     v <not_in> c         the opposite; also written v <!in> c
//     v <in> a or b        v is in one of them; also v <in> any_of(a, b) and v <in> all_of(a, b)
//
// A text contains characters and texts. A literal and a pointer to characters end before the first NUL; a null pointer
// contains nothing. Sets and maps are asked with their own `find`, everything else is searched from the front with <is>.
#ifndef OPWORD_MEMBERSHIP_HPP
#define OPWORD_MEMBERSHIP_HPP

#include <initializer_list>
#include <iterator>
#include <limits>
#include <type_traits>
#include <utility>

#include <opword/comparison.hpp>
#include <opword/core.hpp>
#include <opword/detail/range.hpp>
#include <opword/detail/values.hpp>

namespace opword {

namespace names {
struct in;
struct not_in;
}  // namespace names

namespace detail {

OPWORD_DETAIL_OPPOSITES(in, not_in);

// ---------------------------------------------------------------------------------------------------------------------
// Containers that search by key

template <class Container, class = void>
struct key_of {
    using type = void;
};
template <class Container>
struct key_of<Container, std::void_t<typename Container::key_type>> {
    using type = typename Container::key_type;
};

template <class Container, class Key, class = void>
struct finds : std::false_type {};
template <class Container, class Key>
struct finds<Container, Key,
             std::void_t<decltype(static_cast<bool>(std::declval<Container&>().find(std::declval<Key&>()) ==
                                                    std::declval<Container&>().end()))>> : std::true_type {};

template <class T, class = void>
struct has_mapped_type : std::false_type {};
template <class T>
struct has_mapped_type<T, std::void_t<typename T::mapped_type>> : std::true_type {};

// Converts a number to the type of the keys. Returns false if it lies outside their range.
template <class Key, class Number>
constexpr bool to_key(Number number, Key& key) noexcept
{
    if constexpr (is_integer<Number> && is_integer<Key>) {
        key = static_cast<Key>(number);
        return order_of_integers(promoted(key), promoted(number)) == 0;
    } else {
        if constexpr (is_integer<Key>) {
            // The first number above the range is a power of 2, so it is exact in every floating point type.
            constexpr Number beyond = static_cast<Number>((std::numeric_limits<Key>::max)() / 2 + 1) * 2;
            if (!(number >= static_cast<Number>((std::numeric_limits<Key>::min)()) && number < beyond))
                return false;
        } else if constexpr (std::is_floating_point_v<Number>) {
            constexpr Number infinity = std::numeric_limits<Number>::infinity();
            if ((number > (std::numeric_limits<Key>::max)() && number != infinity) ||
                (number < std::numeric_limits<Key>::lowest() && number != -infinity))
                return false;
        }
        key = static_cast<Key>(number);
        return true;
    }
}

template <class Element, class = void>
struct first_of {
    using type = void;
};
template <class Element>
struct first_of<Element, std::void_t<decltype(std::declval<Element&>().first)>> {
    using type = decltype(std::declval<Element&>().first);
};

// ---------------------------------------------------------------------------------------------------------------------
// The search

using is_word_type = std::remove_const_t<decltype(is)>;

template <class A, class B>
inline constexpr bool is_equality_defined = is_word_type::definition_type::template defined<angle, is_word_type, A&, B&>;

template <class Value, class Container>
constexpr bool search_from_the_front(Value& value, Container& container)
{
    for (auto&& element : container) {
        if constexpr (has_mapped_type<std::remove_cv_t<Container>>::value) {
            if (is.definition().template holds<angle, names::is>(value, element.first))
                return true;
        } else {
            if (is.definition().template holds<angle, names::is>(value, element))
                return true;
        }
    }
    return false;
}

template <class Value, class First>
constexpr bool is_first_equal_defined() noexcept
{
    if constexpr (std::is_void_v<First>)
        return false;
    else
        return is_equality_defined<Value, First>;
}

template <class Value, class Container>
constexpr bool can_search_from_the_front() noexcept
{
    if constexpr (!is_range<Container>::value)
        return false;
    else if constexpr (has_mapped_type<std::remove_cv_t<Container>>::value)
        return is_first_equal_defined<Value, typename first_of<element_of<Container>>::type>();
    else
        return is_equality_defined<Value, element_of<Container>>;
}

// How is a value looked up in a container?
enum class search { in_text, by_key, by_number_key, by_text_key, by_key_then_from_the_front, from_the_front, impossible };

template <class Value, class Container>
constexpr search way_to_search() noexcept
{
    using value = std::remove_cv_t<Value>;
    using container = std::remove_cv_t<Container>;
    using key = typename key_of<container>::type;
    constexpr bool from_the_front = can_search_from_the_front<Value, Container>();
    if constexpr (is_text<container>) {
        if constexpr (std::is_same_v<value, typename text_of<container>::character> ||
                      common_text<value, container>::is_text)
            return search::in_text;
        else
            return search::impossible;
    } else if constexpr (is_number<key> && !std::is_same_v<value, key>) {
        if constexpr (is_number<value> && finds<Container, key>::value &&
                      !(is_128<key> && std::is_floating_point_v<value>))
            return search::by_number_key;
        else
            return from_the_front ? search::from_the_front : search::impossible;
    } else if constexpr (is_plain_text<key> && is_text<value> && from_the_front) {
        return finds<Container, Value>::value ? search::by_key_then_from_the_front : search::from_the_front;
    } else if constexpr (is_plain_text<value> && common_text<value, key>::is_text) {
        return search::by_text_key;
    } else if constexpr (finds<Container, Value>::value) {
        return search::by_key;
    } else if constexpr (common_text<value, key>::is_text) {
        return search::by_text_key;
    } else {
        return from_the_front ? search::from_the_front : search::impossible;
    }
}

template <class Value, class Container>
constexpr bool contains(Value& value, Container& container)
{
    constexpr search way = way_to_search<Value, Container>();
    using plain_value = std::remove_cv_t<Value>;
    using plain_container = std::remove_cv_t<Container>;
    if constexpr (way == search::in_text) {
        if constexpr (std::is_same_v<plain_value, typename text_of<plain_container>::character>) {
            using kind = common_text<plain_container, plain_container>;
            auto const text = to_text<kind>(container);
            return text.content.find(value) != text.content.npos;
        } else {
            using kind = common_text<plain_value, plain_container>;
            auto const text = to_text<kind>(container);
            auto const part = to_text<kind>(value);
            return !text.is_null && !part.is_null && text.content.find(part.content) != text.content.npos;
        }
    } else if constexpr (way == search::by_number_key) {
        typename plain_container::key_type key{};
        if (!to_key(value, key) || !is.definition().template holds<angle, names::is>(value, key))
            return false;
        return !(container.find(key) == container.end());
    } else if constexpr (way == search::by_text_key) {
        using key_type = typename plain_container::key_type;
        auto const text = to_text<common_text<plain_value, key_type>>(value);
        if (text.is_null)
            return false;
        if constexpr (finds<Container, decltype(text.content) const>::value)
            return !(container.find(text.content) == container.end());
        else
            return !(container.find(key_type(text.content)) == container.end());
    } else if constexpr (way == search::by_key) {
        if constexpr (std::is_floating_point_v<plain_value>) {
            if (value != value)  // an ordered container would call not-a-number equal to every key
                return false;
        }
        return !(container.find(value) == container.end());
    } else if constexpr (way == search::by_key_then_from_the_front) {
        // The keys are pointers. The search of the container may look at the addresses only, or fail for a null pointer.
        bool const is_null = to_text<common_text<plain_value, plain_value>>(value).is_null;
        return (!is_null && !(container.find(value) == container.end())) || search_from_the_front(value, container);
    } else {
        return search_from_the_front(value, container);
    }
}

struct in_relation {
    template <class Left, class Right>
    static constexpr bool defined() noexcept
    {
        return way_to_search<Left, Right>() != search::impossible;
    }
    template <class Left, class Right>
    static constexpr bool has_noexcept() noexcept
    {
        return way_to_search<Left, Right>() == search::in_text;
    }
    template <class Left, class Right>
    static constexpr bool holds(Left& value, Right& container) noexcept(has_noexcept<Left, Right>())
    {
        return contains(value, container);
    }
    template <class... Values>
    static constexpr in_relation with(Values&&...) noexcept
    {
        static_assert(never_true<Values...>, "opword: this word takes no values in parentheses");
        return {};
    }
};

}  // namespace detail

inline namespace words {

inline constexpr auto in = detail::comparison_word<names::in>(detail::in_relation{});
inline constexpr auto not_in = !in;

}  // namespace words

}  // namespace opword

#endif
