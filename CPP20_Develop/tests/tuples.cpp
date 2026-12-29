#include "support.hpp"

#include <kit/compare.hpp>
#include <kit/hash.hpp>
#include <kit/nothing.hpp>
#include <kit/stream.hpp>
#include <kit/tuple.hpp>

#include <gtest/gtest.h>

#include <any>
#include <functional>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <tuple>

using kit::get;
using kit::tuple;

namespace {

static_assert(sizeof(tuple<int, char>) == sizeof(std::tuple<int, char>) && sizeof(tuple<kit::nothing, int>) == sizeof(int));
static_assert(std::is_trivially_copyable_v<tuple<int, double>> && std::is_trivially_copyable_v<tuple<>>);
static_assert(!std::is_copy_constructible_v<tuple<only_moves>> && std::is_nothrow_move_constructible_v<tuple<only_moves, int>>);
static_assert(!std::is_nothrow_move_constructible_v<tuple<fragile<true>>> && !std::is_nothrow_move_assignable_v<tuple<fragile<true>>>);
static_assert(!std::is_default_constructible_v<tuple<no_default>> && std::is_default_constructible_v<tuple<int, std::string>>);
static_assert(!std::is_convertible_v<int, tuple<no_default>> && std::is_constructible_v<tuple<no_default>, int>, "explicit if the element is");
static_assert(std::is_convertible_v<int, tuple<long>>);
static_assert(std::is_same_v<decltype(tuple(1, 'y', std::string())), tuple<int, char, std::string>>);

TEST(Tuple, HasDefaultValues)
{
    void* memory = ::operator new(sizeof(tuple<int, double, int*>));
    std::fill_n(static_cast<unsigned char*>(memory), sizeof(tuple<int, double, int*>), static_cast<unsigned char>(0xaa));
    auto* values = ::new (memory) tuple<int, double, int*>;
    EXPECT_EQ(get<0>(*values), 0);
    EXPECT_EQ(get<1>(*values), 0.0);
    EXPECT_EQ(get<2>(*values), nullptr);
    ::operator delete(memory);
}

TEST(Tuple, TakesVariablesConstantsAndMovedValues)
{
    std::string named = "named";
    const std::string constant = "constant";
    std::string moved = "moved, and long enough for the heap";
    tuple<std::string, std::string, std::string, int> values(named, constant, std::move(moved), 5);
    EXPECT_EQ(named, "named");
    EXPECT_TRUE(moved.empty());
    EXPECT_EQ(get<2>(values), "moved, and long enough for the heap");
    EXPECT_EQ(get<int>(values), 5);
    tuple deduced(named, constant, 5);
    static_assert(std::is_same_v<decltype(deduced), tuple<std::string, std::string, int>>);
    tuple<std::any> any(std::any(5));
    tuple<std::any> copy = any;
    EXPECT_EQ(std::any_cast<int>(get<0>(copy)), 5);
}

TEST(Tuple, HoldsReferences)
{
    int number = 1;
    std::string text = "a";
    tuple<int&, const std::string&, int> values(number, text, 7);
    get<0>(values) = 5;
    EXPECT_EQ(number, 5);
    text = "b";
    EXPECT_EQ(get<1>(values), "b");
    const auto& constant = values;
    get<0>(constant) = 6;
    EXPECT_EQ(number, 6) << "a constant tuple of a reference still refers to a changeable object";
    int other = 9;
    tuple<int&> first(number);
    tuple<int&> second(other);
    first = second;
    EXPECT_EQ(number, 9) << "assigning changes the object";
    int a = 0;
    std::string b;
    kit::tie(a, b) = tuple(3, std::string("x"));
    EXPECT_EQ(a, 3);
    EXPECT_EQ(b, "x");
    kit::tie(a, other) = tuple(other, a);
    EXPECT_EQ(a, 9);
    EXPECT_EQ(other, 3);
    tuple<int&&> rvalue(std::move(a));
    static_assert(std::is_same_v<decltype(get<0>(std::move(rvalue))), int&&>);
    static_assert(std::is_same_v<decltype(get<0>(std::declval<const tuple<int>&>())), const int&>);
    static_assert(std::is_same_v<decltype(get<0>(std::declval<tuple<int&>&&>())), int&>);
}

TEST(Tuple, IsTakenApart)
{
    auto [number, letter] = tuple(1, 'y');
    EXPECT_EQ(number, 1);
    EXPECT_EQ(letter, 'y');
    tuple changeable(1, std::string("a"));
    auto& [n, t] = changeable;
    n = 2;
    t += "b";
    EXPECT_TRUE(changeable == tuple(2, std::string("ab")));
    EXPECT_EQ(kit::apply([](auto... each) { return sizeof...(each); }, tuple(1, 2, 3)), 3u);
    EXPECT_EQ(kit::apply([] { return 5; }, tuple<>()), 5);
}

struct with_members {
    int number = 5;
    int plus(int other) const { return number + other; }
};
struct derived : with_members {};
TEST(Tuple, IsAppliedToMembers)
{
    derived object;
    const auto shared = std::make_shared<with_members>();
    EXPECT_EQ(kit::apply(&with_members::plus, tuple(object, 1)), 6);
    EXPECT_EQ(kit::apply(&with_members::plus, tuple(&object, 1)), 6);
    EXPECT_EQ(kit::apply(&with_members::plus, tuple(shared, 1)), 6);
    EXPECT_EQ(kit::apply(&with_members::plus, tuple(std::ref(object), 1)), 6);
    EXPECT_EQ(kit::apply(&with_members::number, tuple(shared)), 5);
    kit::apply(&with_members::number, tuple<derived&>(object)) = 7;
    EXPECT_EQ(object.number, 7);
}

TEST(Tuple, IsVisited)
{
    tuple values(1, 2.5, std::string("x"));
    std::ostringstream out;
    kit::for_each(values, [&](const auto& each) { out << each << ' '; });
    kit::for_each_with_position(values, [&](auto position, auto& each) {
        if constexpr (position == 0)
            each = 9;
        out << position << each << ' ';
    });
    EXPECT_EQ(out.str(), "1 2.5 x 09 12.5 2x ");
    kit::for_each(tuple<>(), [](int) { FAIL(); });
}

TEST(Tuple, Converts)
{
    const tuple<int, const char*> source(1, "text");
    tuple<long, std::string> target = source;
    EXPECT_EQ(get<1>(target), "text");
    target = tuple<int, const char*>(2, "other");
    EXPECT_EQ(get<0>(target), 2);
    tuple<tuple<int>> nested(tuple<int>(3));
    EXPECT_EQ(get<0>(get<0>(nested)), 3);
}

TEST(Tuple, ComparesLikeTheStandardTuple)
{
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b)
            for (int c = 0; c < 3; ++c)
                for (int d = 0; d < 3; ++d) {
                    const tuple own1(a, b);
                    const tuple own2(static_cast<long>(c), static_cast<short>(d));
                    const std::tuple standard1(a, b);
                    const std::tuple standard2(c, d);
                    EXPECT_EQ(own1 == own2, standard1 == standard2);
                    EXPECT_EQ(own1 < own2, standard1 < standard2);
                    EXPECT_EQ(own1 >= own2, standard1 >= standard2);
                }
    EXPECT_TRUE(tuple<>() == tuple<>());
    EXPECT_FALSE(tuple<>() < tuple<>());
    static_assert(std::is_same_v<decltype(tuple(1, 2.0) <=> tuple(1, 2.0)), std::partial_ordering>);
    static_assert(std::is_same_v<decltype(tuple(only_moves(1)) <=> tuple(only_moves(1))), std::weak_ordering>, "only < exists");
    const auto hash = [](const auto& values) { return std::hash<std::remove_cvref_t<decltype(values)>>{}(values); };
    EXPECT_EQ(hash(tuple(1, std::string("a"))), hash(tuple(1, std::string("a"))));
    EXPECT_NE(hash(tuple(1, 2)), hash(tuple(2, 1)));
}

TEST(Tuple, IsPrinted)
{
    std::ostringstream out;
    out << tuple(1, 'y') << tuple<>() << tuple(tuple(std::uint8_t{65}), kit::nothing()) << std::setw(8) << tuple(1);
    EXPECT_EQ(out.str(), "[1; y][][[65]; \xe2\x88\x85]     [1]");
    std::wostringstream wide;
    wide << tuple(1, kit::nothing()) << std::setw(3) << kit::nothing();
    EXPECT_EQ(wide.str(), L"[1; \x2205]  \x2205");
}

template <std::size_t... Positions> auto counted(std::index_sequence<Positions...>)
{
    return tuple<std::integral_constant<std::size_t, Positions>..., std::string>(std::integral_constant<std::size_t, Positions>{}..., "end");
}
TEST(Tuple, CanBeLong)
{
    auto values = counted(std::make_index_sequence<300>{});
    std::size_t sum = 0;
    kit::for_each(values, [&](const auto& each) {
        if constexpr (requires { each(); })
            sum += each();
    });
    EXPECT_EQ(sum, 299u * 300 / 2);
    EXPECT_EQ(get<300>(values), "end");
    const auto copy = values;
    values = copy;
    EXPECT_TRUE(copy == values && copy <= values);
    EXPECT_EQ(sizeof(values), sizeof(std::string)) << "empty elements need no memory";
}

TEST(Tuple, SurvivesFailures)
{
    EXPECT_GT(fail_everywhere([] {
                  tuple<fragile<true>, fragile<false>, int> values(1, 2, 3);
                  auto copy = values;
                  copy = values;
                  auto moved = std::move(copy);
                  moved = std::move(values);
                  swap(moved, copy);
              }),
              8);
}

constexpr bool constant()
{
    tuple<int, char, double> values;
    auto [a, b, c] = values;
    tuple pair(5, 'z');
    kit::tie(a, b) = pair;
    return a == 5 && b == 'z' && c == 0 && get<int>(values) == 0 && pair > tuple(5, 'a');
}
static_assert(constant());

} // namespace
