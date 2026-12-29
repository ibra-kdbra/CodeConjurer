// KIT_ENUM(Name, Type, Enumerators...): an `enum class` whose members can be listed, with their names and values.
//
//   KIT_ENUM(Color, int, Red, Green = 5, Blue);     the same as  enum class Color : int { Red, Green = 5, Blue };
//
// It can stand at file level, in a namespace and in a class, but not in a function. The enumerators are written as in C++, with any constant
// expression, also with earlier enumerators and with a comma at the end. The compiler calculates the values, only the names are read from the text.
//
// Not possible: an attribute at an enumerator, and an earlier enumerator as a template argument (`A, B = twice<A>::value`); both are
// compile errors. The members of an enumeration in a class can be asked for as soon as the class is complete.
#ifndef KIT_ENUMS_HPP
#define KIT_ENUMS_HPP

#include "detail/name.hpp"
#include "optional.hpp"
#include "slice.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <iosfwd>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace kit {

/// One enumerator: its position in the declaration, its name and its value.
template <class E> struct enum_member {
    std::size_t position = 0;
    std::string_view name{};
    E value{};
};

namespace detail {

// The values are found by running the list of enumerators once, as the initializer of an array. In it, each name is an object of this type, so
// that `High = Mid + 5` is an assignment, and `Mid` alone takes the next number.
template <class U> struct enum_run {
    U next{};
};
template <class U> struct enum_probe {
    enum_run<U>* run = nullptr;
    U value{};
    bool assigned = false;

    constexpr enum_probe() = default;
    constexpr enum_probe(const enum_probe&) = default;
    constexpr explicit enum_probe(enum_run<U>* counter) : run(counter) {}
    template <class V> constexpr enum_probe(V) {} // for the declaration of the names, never used

    constexpr operator U() const { return value; }
    constexpr enum_probe& operator=(const enum_probe& other) { return take(other.value); }
    template <class V> constexpr enum_probe& operator=(V number) { return take(static_cast<U>(number)); }
    constexpr enum_probe& take(U number)
    {
        value = number;
        assigned = true;
        return *this;
    }
};
template <class U> struct enum_entry {
    U value;
    constexpr enum_entry(enum_probe<U>& probe) : value(probe.assigned ? probe.value : probe.run->next)
    {
        probe.take(value);
        if constexpr (std::same_as<U, bool>)
            probe.run->next = true;
        else // Behind the largest value the compiler accepts no enumerator without a value, so this may start again.
            probe.run->next = static_cast<U>(static_cast<std::make_unsigned_t<U>>(value) + 1u);
    }
};

template <class E>
concept inspectable = std::is_enum_v<E> && requires { kit_enum_info(E{}); };

// The names in the text of the declaration. Between two single "=" there is one expression and behind it only names. So the commas behind the last
// ">" separate enumerators, and those before it belong to template arguments. What is in brackets or quotes is skipped.
template <std::size_t Count> struct enum_names {
    std::array<std::string_view, Count> item{};
    std::size_t found = 0;
};
constexpr bool is_word(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$' || c == '\\' ||
           static_cast<unsigned char>(c) >= 0x80;
}
template <std::size_t Count> constexpr enum_names<Count> read_enum_names(std::string_view text)
{
    enum_names<Count> names;
    std::size_t uncertain = 0;   // names that belong to an expression if a ">" follows before the next "="
    bool expect_name = true;     // the next word is a name
    int depth = 0;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (is_word(c)) {
            const std::size_t begin = i;
            const bool number = c >= '0' && c <= '9';
            while (i < text.size() && (is_word(text[i]) || (number && text[i] == '\'')))
                ++i;
            if (expect_name && depth == 0) {
                if (names.found < Count)
                    names.item[names.found] = text.substr(begin, i - begin);
                ++names.found;
                ++uncertain;
                expect_name = false;
            }
            continue;
        }
        ++i;
        if (c == '"' || c == '\'') {
            while (i < text.size() && text[i] != c)
                i += text[i] == '\\' ? 2 : 1;
            ++i;
        } else if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if (c == ')' || c == ']' || c == '}') {
            --depth;
        } else if (depth > 0) {
            continue;
        } else if (c == ',') {
            expect_name = true;
        } else if (c == '>') {
            names.found -= uncertain;
            uncertain = 0;
            expect_name = false;
        } else if (c == '=') {
            const char before = i >= 2 ? text[i - 2] : '\0';
            if (i < text.size() && text[i] == '=')
                ++i;
            else if (before != '!' && before != '<' && before != '>')
                uncertain = 0;
            expect_name = false;
        } else if (c != ' ' && c != '\t' && c != '\n') {
            expect_name = false;
        }
    }
    return names;
}

template <class E> struct enum_table {
    using info = decltype(kit_enum_info(E{}));
    using number = std::underlying_type_t<E>;
    using probe = typename info::kit_probe;
    static constexpr std::size_t count = sizeof(probe) / sizeof(enum_probe<number>);

    static constexpr std::array<number, count> values = [] {
        std::array<number, count> result{};
        enum_run<number> run;
        [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
            probe all{(static_cast<void>(Positions), enum_probe<number>(&run))...};
            all.kit_run(result);
        }(std::make_index_sequence<count>{});
        return result;
    }();
    static constexpr enum_names<count> names = detail::read_enum_names<count>(info::kit_text);
    static_assert(names.found == count, "KIT_ENUM: the names of the enumerators cannot be read");

    static constexpr std::array<enum_member<E>, count> members = [] {
        std::array<enum_member<E>, count> result{};
        for (std::size_t i = 0; i < count; ++i)
            result[i] = enum_member<E>{i, names.item[i], static_cast<E>(values[i])};
        return result;
    }();
    // The positions in the order of the values. If values are equal, the one declared first is the first.
    static constexpr std::array<std::size_t, count> by_value = [] {
        std::array<std::size_t, count> result{};
        bool sorted = true;
        for (std::size_t i = 0; i < count; ++i) {
            result[i] = i;
            sorted = sorted && (i == 0 || values[i - 1] <= values[i]);
        }
        if (!sorted)
            std::sort(result.begin(), result.end(), [](std::size_t a, std::size_t b) { return values[a] != values[b] ? values[a] < values[b] : a < b; });
        return result;
    }();

    static constexpr std::size_t none = static_cast<std::size_t>(-1);
    // The position of the first member with this value, or `none`.
    static constexpr std::size_t find(number wanted) noexcept
    {
        std::size_t begin = 0;
        std::size_t end = count;
        while (begin < end) {
            const std::size_t middle = begin + (end - begin) / 2;
            if (values[by_value[middle]] < wanted)
                begin = middle + 1;
            else
                end = middle;
        }
        return begin < count && values[by_value[begin]] == wanted ? by_value[begin] : none;
    }
};

constexpr char small_letter(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
constexpr bool equal_ignoring_case(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (small_letter(a[i]) != small_letter(b[i]))
            return false;
    return true;
}

// The namespaces and classes around the enumeration, and its own name.
template <class E> constexpr auto full_enum_name() noexcept
{
    constexpr std::string_view holder = detail::long_name<typename enum_table<E>::info>();
    constexpr std::string_view own = enum_table<E>::info::kit_name;
    constexpr std::size_t around = holder.size() - detail::last_part(holder).size();
    std::array<char, around + own.size()> result{};
    std::copy_n(holder.data(), around, result.data());
    std::copy_n(own.data(), own.size(), result.data() + around);
    return result;
}
template <class E> inline constexpr auto full_enum_name_of = detail::full_enum_name<E>();

// The number as text; also for char and bool, whose values are numbers here.
template <class E> constexpr auto shown_number(E value) noexcept
{
    using number = std::underlying_type_t<E>;
    return static_cast<std::conditional_t<std::is_signed_v<number>, long long, unsigned long long>>(static_cast<number>(value));
}

template <class Character, class Traits, class E> auto& write_enum(std::basic_ostream<Character, Traits>& out, E value);

} // namespace detail

/// Was E declared with KIT_ENUM?
template <class E>
concept inspectable_enum = detail::inspectable<E>;

/// How many enumerators has E?
template <inspectable_enum E> inline constexpr std::size_t enum_count = detail::enum_table<E>::count;
/// All enumerators in the order of the declaration.
template <inspectable_enum E> constexpr slice<const enum_member<E>> enum_members() noexcept
{
    return slice<const enum_member<E>>(detail::enum_table<E>::members.data(), enum_count<E>);
}
/// The name of the enumeration, without and with the namespaces and classes around it.
template <inspectable_enum E> constexpr std::string_view enum_name() noexcept { return detail::enum_table<E>::info::kit_name; }
template <inspectable_enum E> constexpr std::string_view full_enum_name() noexcept
{
    return std::string_view(detail::full_enum_name_of<E>.data(), detail::full_enum_name_of<E>.size());
}

/// The name of a value, or nothing if no enumerator has it. If several have it, the one that is declared first. Logarithmic time.
template <inspectable_enum E> constexpr optional<std::string_view> name_of(E value) noexcept
{
    using table = detail::enum_table<E>;
    const std::size_t position = table::find(static_cast<std::underlying_type_t<E>>(value));
    if (position == table::none)
        return none;
    return table::members[position].name;
}
/// The value with this name, or nothing. The second form does not distinguish A to Z from a to z. Linear time.
template <inspectable_enum E> constexpr optional<E> enum_from_name(std::string_view name) noexcept
{
    for (const enum_member<E>& member : detail::enum_table<E>::members)
        if (member.name == name)
            return member.value;
    return none;
}
template <inspectable_enum E> constexpr optional<E> enum_from_name_ignoring_case(std::string_view name) noexcept
{
    if (const auto exact = kit::enum_from_name<E>(name))
        return exact;
    for (const enum_member<E>& member : detail::enum_table<E>::members)
        if (detail::equal_ignoring_case(member.name, name))
            return member.value;
    return none;
}
/// The member with this number, or nothing. The number can have any type and is never cut: 257 is no member of an enumeration with 8 bits.
template <inspectable_enum E, std::integral Number> constexpr optional<E> enum_from_number(Number number) noexcept
{
    using table = detail::enum_table<E>;
    using plain = typename table::number;
    const plain cut = static_cast<plain>(number);
    if (static_cast<Number>(cut) != number || (cut < plain{}) != (number < Number{}) || table::find(cut) == table::none)
        return none;
    return static_cast<E>(cut);
}
/// Is this number, or this value, a member?
template <inspectable_enum E, std::integral Number> constexpr bool is_member(Number number) noexcept
{
    return kit::enum_from_number<E>(number).has_value();
}
template <inspectable_enum E> constexpr bool is_member(E value) noexcept { return kit::name_of(value).has_value(); }

/// The members with the largest and the smallest value.
template <inspectable_enum E> constexpr E enum_largest() noexcept
{
    return static_cast<E>(detail::enum_table<E>::values[detail::enum_table<E>::by_value[enum_count<E> - 1]]);
}
template <inspectable_enum E> constexpr E enum_smallest() noexcept
{
    return static_cast<E>(detail::enum_table<E>::values[detail::enum_table<E>::by_value[0]]);
}

/// Text for people: "Pear (3)", or "[unknown] (5)" if no enumerator has this value.
template <inspectable_enum E> constexpr std::string describe(E value)
{
    std::string result(kit::name_of(value).value_or(std::string_view("[unknown]")));
    result += " (";
    result += std::to_string(detail::shown_number(value));
    result += ')';
    return result;
}

template <class E> struct detail::enum_text {
    static std::string describe(E value) { return kit::describe(value); }
    static constexpr bool is_member(E value) noexcept { return kit::is_member(value); }
};

// For the operator << that each enumeration has. The text is written like a std::string, so width and fill hold for all of it.
template <class Character, class Traits, class E> auto& detail::write_enum(std::basic_ostream<Character, Traits>& out, E value)
{
    return out << detail::converted_text<Character, Traits>(kit::describe(value));
}

/// For enumerators that stand for bits: the names of the bits that are set, in the order of the declaration, "R | X". Bits without a name follow as
/// a number, "R | X | 64". A value without bits has the name of the enumerator with this value, or is "0".
template <inspectable_enum E> constexpr std::string describe_flags(E value)
{
    using table = detail::enum_table<E>;
    using number = typename table::number;
    static_assert(!std::same_as<number, bool>, "describe_flags: an enumeration with bool has no bits");
    using bits = std::make_unsigned_t<number>;
    if (static_cast<number>(value) == number{})
        return std::string(kit::name_of(value).value_or(std::string_view("0")));
    bits rest = static_cast<bits>(value);
    std::string result;
    const auto add = [&](std::string_view text) {
        if (!result.empty())
            result += " | ";
        result += text;
    };
    // First the single bits, then enumerators for several bits that are not known alone.
    for (const bool single : {true, false})
        for (const enum_member<E>& member : table::members) {
            const bits wanted = static_cast<bits>(member.value);
            const bool is_single = (wanted & static_cast<bits>(wanted - 1)) == 0;
            if (wanted != 0 && is_single == single && (rest & wanted) == wanted) {
                add(member.name);
                rest = static_cast<bits>(rest & static_cast<bits>(~wanted));
            }
        }
    if (rest != 0)
        add(std::to_string(static_cast<unsigned long long>(rest)));
    return result;
}

} // namespace kit

// ---- the macro ----

// Removes a comma at the end of the list, which is allowed for enumerators, but not for the members of a class. Up to 1024 enumerators.
#define KIT_DETAIL_PARENTHESES ()
#define KIT_DETAIL_EXPAND(...) KIT_DETAIL_EXPAND1(KIT_DETAIL_EXPAND1(KIT_DETAIL_EXPAND1(KIT_DETAIL_EXPAND1(__VA_ARGS__))))
#define KIT_DETAIL_EXPAND1(...) KIT_DETAIL_EXPAND2(KIT_DETAIL_EXPAND2(KIT_DETAIL_EXPAND2(KIT_DETAIL_EXPAND2(__VA_ARGS__))))
#define KIT_DETAIL_EXPAND2(...) KIT_DETAIL_EXPAND3(KIT_DETAIL_EXPAND3(KIT_DETAIL_EXPAND3(KIT_DETAIL_EXPAND3(__VA_ARGS__))))
#define KIT_DETAIL_EXPAND3(...) KIT_DETAIL_EXPAND4(KIT_DETAIL_EXPAND4(KIT_DETAIL_EXPAND4(KIT_DETAIL_EXPAND4(__VA_ARGS__))))
#define KIT_DETAIL_EXPAND4(...) KIT_DETAIL_EXPAND5(KIT_DETAIL_EXPAND5(KIT_DETAIL_EXPAND5(KIT_DETAIL_EXPAND5(__VA_ARGS__))))
#define KIT_DETAIL_EXPAND5(...) __VA_ARGS__
#define KIT_DETAIL_WITHOUT_END(first, ...) first __VA_OPT__(, KIT_DETAIL_AGAIN KIT_DETAIL_PARENTHESES(__VA_ARGS__))
#define KIT_DETAIL_AGAIN() KIT_DETAIL_WITHOUT_END

// The second copy of the list only calculates the values. Warnings about it would repeat those about the enumeration itself.
#define KIT_ENUM(Name, Type, ...)                                                                                      \
    struct kit_enum_##Name {                                                                                           \
        enum class Name : Type { __VA_ARGS__ };                                                                        \
        using kit_number = ::std::underlying_type_t<Name>;                                                             \
        _Pragma("GCC diagnostic push")                                                                                 \
        _Pragma("GCC diagnostic ignored \"-Wconversion\"")                                                             \
        _Pragma("GCC diagnostic ignored \"-Wsign-conversion\"")                                                        \
        _Pragma("GCC diagnostic ignored \"-Wsign-compare\"")                                                           \
        _Pragma("GCC diagnostic ignored \"-Wparentheses\"")                                                            \
        struct kit_probe {                                                                                             \
            ::kit::detail::enum_probe<kit_number> KIT_DETAIL_EXPAND(KIT_DETAIL_WITHOUT_END(__VA_ARGS__));              \
            template <class KitResult> constexpr void kit_run(KitResult& kit_result)                                   \
            {                                                                                                          \
                ::kit::detail::enum_entry<kit_number> kit_all[] = {__VA_ARGS__};                                       \
                ::std::size_t kit_position = 0;                                                                        \
                for (auto& kit_each : kit_all)                                                                         \
                    kit_result[kit_position++] = kit_each.value;                                                       \
            }                                                                                                          \
        };                                                                                                             \
        _Pragma("GCC diagnostic pop")                                                                                  \
        [[maybe_unused]] static constexpr ::std::string_view kit_name = #Name;                                         \
        [[maybe_unused]] static constexpr ::std::string_view kit_text = #__VA_ARGS__;                                  \
        [[maybe_unused]] friend constexpr kit_enum_##Name kit_enum_info(Name) { return {}; }                           \
        template <class KitCharacter, class KitTraits>                                                                 \
        friend ::std::basic_ostream<KitCharacter, KitTraits>& operator<<(                                              \
            ::std::basic_ostream<KitCharacter, KitTraits>& kit_out, Name kit_value)                                    \
        {                                                                                                              \
            return ::kit::detail::write_enum(kit_out, kit_value);                                                      \
        }                                                                                                              \
    };                                                                                                                 \
    using Name = kit_enum_##Name::Name

#endif
