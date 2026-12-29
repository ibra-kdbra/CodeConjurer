// Types for the tests of the serialization, and random values of everything that can be stored.
#ifndef TESTS_STORED_TYPES_HPP
#define TESTS_STORED_TYPES_HPP

#include <kit/array.hpp>
#include <kit/bits.hpp>
#include <kit/compare.hpp>
#include <kit/enums.hpp>
#include <kit/hash.hpp>
#include <kit/nothing.hpp>
#include <kit/optional.hpp>
#include <kit/record.hpp>
#include <kit/serialize_std.hpp>
#include <kit/sorted.hpp>
#include <kit/strong.hpp>
#include <kit/text.hpp>
#include <kit/tuple.hpp>
#include <kit/variant.hpp>

#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

KIT_ENUM(Fruit, std::uint16_t, Apple = 1, Pear = 3, Plum = 0xffff);
enum class Plain : std::int8_t { a = -1, b = 100 };

struct Meters : kit::strong<Meters, double, kit::serializable> {
    using strong::strong;
};

struct Address {
    std::string town;
    std::int32_t numbers[2][3] = {};
    bool operator==(const Address&) const = default;
};
template <> struct kit::described<Address> {
    static constexpr auto members() { return kit::members(member("town", &Address::town), &Address::numbers); }
};

class Person {
public:
    std::string name;
    std::vector<Address> addresses;
    std::map<std::string, std::vector<std::optional<std::int32_t>>> notes;
    Fruit fruit = Fruit::Apple;
    static constexpr auto kit_members()
    {
        return kit::members(kit::member("name", &Person::name), kit::member("addresses", &Person::addresses), &Person::notes, kit::member("fruit", &Person::fruit));
    }
    bool operator==(const Person&) const = default;
};

struct Tree {
    std::uint8_t value = 0;
    std::vector<Tree> children;
    std::unique_ptr<Tree> next;
    static constexpr auto kit_members() { return kit::members(kit::member("value", &Tree::value), kit::member("children", &Tree::children), kit::member("next", &Tree::next)); }
    friend bool operator==(const Tree& a, const Tree& b)
    {
        return a.value == b.value && a.children == b.children && !a.next == !b.next && (!a.next || *a.next == *b.next);
    }
};

// No default value, and written by a codec of its own: reading can do more than reading the members.
struct Fraction {
    std::int32_t above;
    std::int32_t below;
    Fraction(std::int32_t a, std::int32_t b) : above(a), below(b) {}
    bool operator==(const Fraction&) const = default;
};
template <> struct kit::codec<Fraction> {
    static constexpr std::size_t smallest() { return 8; }
    template <class Out> static void write(Out& out, const Fraction& value)
    {
        out.write(value.above);
        out.write(value.below);
    }
    template <class In> static Fraction read(In& in)
    {
        const auto above = in.template read<std::int32_t>();
        const std::size_t begin = in.position();
        const auto below = in.template read<std::int32_t>();
        if (below == 0)
            in.fail(read_error_kind::bad_value, begin);
        return Fraction(above, below);
    }
};

// ---- random values ----

using random_source = std::mt19937_64;
template <class T> struct random_value;
template <class T> T any(random_source& random) { return random_value<T>::make(random); }

template <class T>
    requires std::is_integral_v<T>
struct random_value<T> {
    static T make(random_source& random)
    {
        if constexpr (std::is_same_v<T, bool>)
            return random() % 2 == 0;
        else
            return static_cast<T>(random() >> (random() % 64));
    }
};
template <class T>
    requires std::is_floating_point_v<T>
struct random_value<T> {
    static T make(random_source& random)
    {
        switch (random() % 8) {
        case 0: return std::numeric_limits<T>::infinity();
        case 1: return -T{0};
        case 2: return std::numeric_limits<T>::denorm_min();
        case 3: return std::numeric_limits<T>::max();
        default: return static_cast<T>(std::ldexp(static_cast<double>(random()), static_cast<int>(random() % 100) - 80));
        }
    }
};
template <> struct random_value<std::byte> {
    static std::byte make(random_source& random) { return static_cast<std::byte>(random()); }
};
template <> struct random_value<Fruit> {
    static Fruit make(random_source& random) { return kit::enum_members<Fruit>()[random() % kit::enum_count<Fruit>].value; }
};
template <> struct random_value<Plain> {
    static Plain make(random_source& random) { return static_cast<Plain>(random()); }
};
template <> struct random_value<kit::nothing> {
    static kit::nothing make(random_source&) { return {}; }
};
template <> struct random_value<std::monostate> {
    static std::monostate make(random_source&) { return {}; }
};
template <> struct random_value<std::string> {
    static std::string make(random_source& random)
    {
        std::string text(random() % 40, '\0');
        for (char& each : text)
            each = static_cast<char>(random());
        return text;
    }
};
template <std::size_t Capacity> struct random_value<kit::fixed_text<Capacity>> {
    static kit::fixed_text<Capacity> make(random_source& random) { return kit::fixed_text<Capacity>(kit::text_view(any<std::string>(random)).first_at_most(Capacity)); }
};
template <class List> struct random_list {
    static List make(random_source& random)
    {
        List result;
        for (std::size_t i = random() % 12; i > 0; --i)
            result.push_back(any<typename List::value_type>(random));
        return result;
    }
};
template <class T> struct random_value<std::vector<T>> : random_list<std::vector<T>> {};
template <class T> struct random_value<kit::growing_array<T>> : random_list<kit::growing_array<T>> {};
template <class T> struct random_value<kit::heap_array<T>> {
    static kit::heap_array<T> make(random_source& random)
    {
        auto elements = any<std::vector<T>>(random);
        return kit::heap_array<T>(kit::moving(elements));
    }
};
template <class T, class Less> struct random_value<kit::sorted_set<T, Less>> {
    static kit::sorted_set<T, Less> make(random_source& random)
    {
        auto elements = any<std::vector<T>>(random);
        return kit::sorted_set<T, Less>(kit::moving(elements));
    }
};
template <class T, std::size_t Count> struct random_value<std::array<T, Count>> {
    static std::array<T, Count> make(random_source& random)
    {
        std::array<T, Count> result{};
        for (T& each : result)
            each = any<T>(random);
        return result;
    }
};
template <class T, std::size_t Count> struct random_value<kit::fixed_array<T, Count>> {
    static kit::fixed_array<T, Count> make(random_source& random)
    {
        kit::fixed_array<T, Count> result;
        for (T& each : result)
            each = any<T>(random);
        return result;
    }
};
template <std::size_t Count> struct random_value<kit::bit_set<Count>> {
    static kit::bit_set<Count> make(random_source& random)
    {
        kit::bit_set<Count> result;
        for (std::size_t i = 0; i < Count; ++i)
            result.set(i, random() % 2 == 0);
        return result;
    }
};
template <std::size_t Count> struct random_value<std::bitset<Count>> {
    static std::bitset<Count> make(random_source& random)
    {
        std::bitset<Count> result;
        for (std::size_t i = 0; i < Count; ++i)
            result.set(i, random() % 2 == 0);
        return result;
    }
};
template <class Set> struct random_set {
    static Set make(random_source& random)
    {
        Set result;
        for (std::size_t i = random() % 12; i > 0; --i)
            result.insert(any<typename Set::value_type>(random));
        return result;
    }
};
template <class First, class Second> struct random_value<std::pair<First, Second>> {
    static std::pair<First, Second> make(random_source& random)
    {
        auto first = any<std::remove_const_t<First>>(random);
        return {std::move(first), any<Second>(random)};
    }
};
template <class K, class V> struct random_value<std::map<K, V>> : random_set<std::map<K, V>> {};
template <class K, class V, class H> struct random_value<std::unordered_map<K, V, H>> : random_set<std::unordered_map<K, V, H>> {};
template <class K> struct random_value<std::set<K>> : random_set<std::set<K>> {};
template <class K, class H> struct random_value<std::unordered_set<K, H>> : random_set<std::unordered_set<K, H>> {};
template <class T> struct random_value<std::optional<T>> {
    static std::optional<T> make(random_source& random) { return random() % 2 ? std::optional<T>(any<T>(random)) : std::nullopt; }
};
template <class T> struct random_value<kit::optional<T>> {
    static kit::optional<T> make(random_source& random) { return random() % 2 ? kit::optional<T>(any<T>(random)) : kit::none; }
};
template <class T, class Rule> struct random_value<kit::compact_optional<T, Rule>> {
    static kit::compact_optional<T, Rule> make(random_source& random) { return random() % 2 ? kit::compact_optional<T, Rule>(any<T>(random)) : kit::none; }
};
template <class T> struct random_value<std::unique_ptr<T>> {
    static std::unique_ptr<T> make(random_source& random) { return random() % 2 ? std::make_unique<T>(any<T>(random)) : nullptr; }
};
template <class... Ts> struct random_value<std::tuple<Ts...>> {
    static std::tuple<Ts...> make(random_source& random) { return std::tuple<Ts...>{any<Ts>(random)...}; }
};
template <class... Ts> struct random_value<kit::tuple<Ts...>> {
    static kit::tuple<Ts...> make(random_source& random) { return kit::tuple<Ts...>{any<Ts>(random)...}; }
};
template <class... Ts> struct random_value<std::variant<Ts...>> {
    static std::variant<Ts...> make(random_source& random)
    {
        return kit::detail::with_position<0, sizeof...(Ts)>(random() % sizeof...(Ts), [&](auto position) {
            return std::variant<Ts...>(std::in_place_index<position>, any<kit::type_at<position, kit::type_list<Ts...>>>(random));
        });
    }
};
template <class... Ts> struct random_value<kit::variant<Ts...>> {
    static kit::variant<Ts...> make(random_source& random)
    {
        return kit::detail::with_position<0, sizeof...(Ts)>(random() % sizeof...(Ts), [&](auto position) {
            return kit::variant<Ts...>(std::in_place_index<position>, any<kit::type_at<position, kit::type_list<Ts...>>>(random));
        });
    }
};
template <class... Ts> struct random_value<kit::sparse_record<Ts...>> {
    static kit::sparse_record<Ts...> make(random_source& random)
    {
        return kit::sparse_record<Ts...>::build([&](auto) { return random() % 2 == 0; }, [&](auto position) { return any<kit::type_at<position, kit::type_list<Ts...>>>(random); });
    }
};
template <class Number, class Unit> struct random_value<std::chrono::duration<Number, Unit>> {
    static std::chrono::duration<Number, Unit> make(random_source& random) { return std::chrono::duration<Number, Unit>(any<Number>(random)); }
};
template <> struct random_value<Meters> {
    static Meters make(random_source& random) { return Meters(any<double>(random)); }
};
template <> struct random_value<Address> {
    static Address make(random_source& random)
    {
        Address result{any<std::string>(random), {}};
        for (auto& row : result.numbers)
            for (auto& each : row)
                each = any<std::int32_t>(random);
        return result;
    }
};
template <> struct random_value<Person> {
    static Person make(random_source& random)
    {
        Person result;
        result.name = any<std::string>(random);
        result.addresses = any<std::vector<Address>>(random);
        result.notes = any<decltype(result.notes)>(random);
        result.fruit = any<Fruit>(random);
        return result;
    }
};
template <> struct random_value<Tree> {
    static Tree make(random_source& random, int depth = 4)
    {
        Tree result;
        result.value = any<std::uint8_t>(random);
        if (depth > 0) {
            for (std::size_t i = random() % 4; i > 0; --i)
                result.children.push_back(make(random, depth - 1));
            if (random() % 2)
                result.next = std::make_unique<Tree>(make(random, depth - 1));
        }
        return result;
    }
};
template <> struct random_value<Fraction> {
    static Fraction make(random_source& random) { return {any<std::int32_t>(random), static_cast<std::int32_t>(random() % 1000 + 1)}; }
};

using all_stored_types = kit::type_list<
    bool, char, signed char, unsigned char, char8_t, char16_t, char32_t, std::int16_t, std::uint16_t, std::int32_t, std::uint32_t, std::int64_t, std::uint64_t,
    long long, float, double, std::byte, Fruit, Plain, std::string, kit::fixed_text<7>, std::vector<std::uint8_t>, std::vector<double>, std::vector<bool>,
    std::vector<std::string>, std::vector<std::vector<std::vector<std::int16_t>>>, std::array<std::int16_t, 3>, std::array<std::string, 2>, std::array<int, 0>,
    std::map<std::string, std::vector<std::optional<std::int32_t>>>, std::set<std::int32_t>, std::unordered_map<std::string, std::int32_t>,
    std::unordered_set<std::int64_t>, std::unordered_map<std::int8_t, std::unordered_set<std::string>>, std::optional<std::string>, std::unique_ptr<std::string>,
    std::variant<std::monostate, std::int32_t, std::string, std::int32_t>, std::variant<std::unique_ptr<int>, std::vector<std::unique_ptr<int>>>,
    std::tuple<std::int32_t, std::string, std::int32_t>, std::tuple<>, std::pair<bool, std::unique_ptr<double>>, std::bitset<13>, std::bitset<64>,
    std::chrono::nanoseconds, std::chrono::duration<double>, kit::growing_array<std::string>, kit::growing_array<std::uint32_t>, kit::heap_array<std::string>,
    kit::fixed_array<std::uint16_t, 5>, kit::fixed_array<std::string, 2>, kit::fixed_array<int, 0>, kit::sorted_set<std::string>, kit::sorted_set<std::int32_t>,
    kit::bit_set<10>, kit::bit_set<100>, kit::nothing, kit::optional<std::string>, kit::compact_optional<double>, kit::tuple<char, double, char>, kit::tuple<>,
    kit::variant<std::int32_t, std::string, std::unique_ptr<int>>, kit::sparse_record<std::uint8_t, std::string, std::uint32_t, std::vector<bool>>, Meters, Address, Person,
    Tree>;

// Like ==, but a unique_ptr is compared by its object.
template <class T> bool same(const T& a, const T& b)
{
    if constexpr (kit::full_type_name<T>().find("unique_ptr") != std::string_view::npos)
        return kit::to_bytes(a) == kit::to_bytes(b);
    else
        return a == b;
}

#endif
