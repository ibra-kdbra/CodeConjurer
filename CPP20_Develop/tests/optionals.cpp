#include "support.hpp"

#include <kit/compare.hpp>
#include <kit/hash.hpp>
#include <kit/optional.hpp>
#include <kit/stream.hpp>

#include <gtest/gtest.h>

#include <any>
#include <cmath>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using kit::compact_optional;
using kit::none;
using kit::optional;

namespace {

static_assert(sizeof(optional<int>) == sizeof(std::optional<int>) && sizeof(optional<int&>) == sizeof(int*) && sizeof(compact_optional<double>) == 8);
static_assert(std::is_trivially_copyable_v<optional<int>> && std::is_trivially_destructible_v<optional<int>> && std::is_trivially_copyable_v<compact_optional<float>>);
static_assert(!std::is_copy_constructible_v<optional<only_moves>> && std::is_nothrow_move_constructible_v<optional<only_moves>>);
static_assert(!std::is_copy_assignable_v<optional<only_moves>> && std::is_move_assignable_v<optional<only_moves>>);
static_assert(!std::is_nothrow_move_constructible_v<optional<fragile<true>>> && !std::is_nothrow_move_assignable_v<optional<fragile<true>>>);
static_assert(std::is_nothrow_move_constructible_v<optional<fragile<false>>>);
static_assert(!std::is_convertible_v<int, optional<no_default>> && std::is_constructible_v<optional<no_default>, int>);

template <class T> class OptionalOf : public testing::Test {};
using element_types = testing::Types<int, std::string, wide_aligned, only_moves, fragile<false>, fragile<true>>;
TYPED_TEST_SUITE(OptionalOf, element_types);

TYPED_TEST(OptionalOf, BehavesLikeTheStandardOptional)
{
    using T = TypeParam;
    std::mt19937 random(7);
    {
        optional<T> own[3];
        std::optional<T> standard[3];
        for (int round = 0; round < 20000; ++round) {
            const std::size_t a = random() % 3;
            const std::size_t b = random() % 3;
            const int number = static_cast<int>(random() % 100);
            switch (random() % 9) {
            case 0: own[a] = make<T>(number), standard[a] = make<T>(number); break;
            case 1: own[a].reset(), standard[a].reset(); break;
            case 2: own[a].emplace(make<T>(number)), standard[a].emplace(make<T>(number)); break;
            case 3: own[a] = none, standard[a] = std::nullopt; break;
            case 4:
                if constexpr (std::is_copy_constructible_v<T>)
                    own[a] = own[b], standard[a] = standard[b];
                break;
            case 5:
                if (a != b)
                    own[a] = std::move(own[b]), standard[a] = std::move(standard[b]);
                break;
            case 6: swap(own[a], own[b]), std::swap(standard[a], standard[b]); break;
            case 7: {
                optional<T> moved(std::move(own[a]));
                std::optional<T> standard_moved(std::move(standard[a]));
                own[b] = std::move(moved), standard[b] = std::move(standard_moved);
                break;
            }
            default:
                if constexpr (std::is_copy_constructible_v<T>) {
                    optional<T> copy(own[a]);
                    std::optional<T> standard_copy(standard[a]);
                    EXPECT_TRUE(copy == own[a]);
                    EXPECT_EQ(copy.value_or(make<T>(5)) == make<T>(5), standard_copy.value_or(make<T>(5)) == make<T>(5));
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                ASSERT_EQ(own[i].has_value(), standard[i].has_value());
                if (standard[i]) {
                    ASSERT_TRUE(*own[i] == *standard[i]);
                }
            }
        }
    }
    EXPECT_EQ(ledger::living, 0);
}

TEST(Optional, GivesItsValueOrAnother)
{
    const optional<int> five = 5;
    const optional<int> empty;
    EXPECT_EQ(five.value(), 5);
    EXPECT_THROW(static_cast<void>(empty.value()), kit::no_value);
    EXPECT_EQ(empty.value_or(3), 3);
    int calls = 0;
    const auto make_seven = [&] { return ++calls, 7; };
    EXPECT_EQ(five.value_or_call(make_seven), 5);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(empty.value_or_call(make_seven), 7);
    EXPECT_EQ(*optional<only_moves>(only_moves(4)).value_or(only_moves(1)).value, 4);
    EXPECT_TRUE(five.holds_and([](int value) { return value > 4; }));
    EXPECT_FALSE(five.holds_and([](int value) { return value > 5; }));
    EXPECT_FALSE(empty.holds_and([](int) -> bool { throw planned_failure(); }));
}

TEST(Optional, AppliesFunctions)
{
    optional<std::string> text = "abc";
    const optional<std::string>& constant = text;
    optional<std::string> empty;

    static_assert(std::is_same_v<decltype(text.apply(&std::string::size)), optional<std::size_t>>);
    EXPECT_EQ(*text.apply(&std::string::size), 3u);
    EXPECT_FALSE(empty.apply(&std::string::size).has_value());

    // A generic function sees exactly the constness of the value.
    const auto kind = [](auto&& value) { return std::is_const_v<std::remove_reference_t<decltype(value)>> ? 1 : std::is_lvalue_reference_v<decltype(value)> ? 2 : 3; };
    EXPECT_EQ(*text.apply(kind), 2);
    EXPECT_EQ(*constant.apply(kind), 1);
    EXPECT_EQ(*optional<std::string>("x").apply(kind), 3);

    // A reference stays a reference to the same object.
    auto first = text.apply([](auto& value) -> auto& { return value[0]; });
    static_assert(std::is_same_v<decltype(first), optional<char&>>);
    *first = 'X';
    EXPECT_EQ(*text, "Xbc");
    static_assert(std::is_same_v<decltype(constant.apply([](auto& value) -> auto& { return value[0]; })), optional<const char&>>);
    EXPECT_FALSE(empty.apply([](auto& value) -> auto& { return value[0]; }).has_value());

    // A function without a result.
    static_assert(std::is_void_v<decltype(text.apply([](auto&) {}))>);
    int calls = 0;
    text.apply([&](auto&) { ++calls; });
    empty.apply([&](auto&) { ++calls; });
    EXPECT_EQ(calls, 1);

    // The value moves out of a temporary optional.
    const optional<std::string> taken = std::move(text).apply([](std::string&& value) { return std::move(value); });
    EXPECT_EQ(*taken, "Xbc");
    EXPECT_TRUE(text->empty());

    const auto half = [](int value) { return value % 2 == 0 ? optional(value / 2) : none; };
    EXPECT_EQ(*optional(8).and_then(half).and_then(half), 2);
    EXPECT_FALSE(optional(6).and_then(half).and_then(half).has_value());
}

TEST(Optional, RefersToObjects)
{
    int number = 1;
    int other = 2;
    optional<int&> reference = number;
    *reference = 5;
    EXPECT_EQ(number, 5);
    reference = other;
    EXPECT_EQ(number, 5) << "assigning changes the reference, not the object";
    EXPECT_EQ(reference.address(), &other);
    const optional<const int&> constant = reference;
    EXPECT_EQ(constant.address(), &other);
    EXPECT_EQ(constant.value_or(7), 2);
    reference = none;
    EXPECT_FALSE(reference.has_value());
    EXPECT_FALSE(optional<const int&>(reference).has_value());
    EXPECT_THROW(static_cast<void>(reference.value()), kit::no_value);
    static_assert(!std::is_constructible_v<optional<const int&>, int>, "a temporary object would be gone");
    static_assert(!std::is_constructible_v<optional<int&>, const int&>);
}

template <class Own> void becomes_empty(Own value)
{
    ASSERT_TRUE(value.has_value());
    value = {};
    EXPECT_FALSE(value.has_value());
}
TEST(Optional, IsEmptyAfterEmptyBraces)
{
    int number = 1;
    becomes_empty(std::optional(1));
    becomes_empty(optional(1));
    becomes_empty(optional(true));
    becomes_empty(optional(1.5));
    becomes_empty(optional(&number));
    becomes_empty(optional(std::byte{1}));
    becomes_empty(optional(std::string("text")));
    becomes_empty(optional(std::vector{1}));
    becomes_empty(optional(std::make_unique<int>(1)));
    becomes_empty(optional<int&>(number));
    becomes_empty(kit::compact_optional<double>(1.0));
    optional<int> other;
    other = number;
    EXPECT_EQ(*other, 1);
    other = 'a';
    EXPECT_EQ(*other, 97);
}

TEST(Optional, IsEmptyAfterAFailedReplacement)
{
    optional<fragile<false>> value(std::in_place, 1);
    ledger::steps_left = 1;
    EXPECT_THROW(value.emplace(2), planned_failure);
    EXPECT_FALSE(value.has_value());
    EXPECT_EQ(ledger::living, 0) << "the old value was destroyed once";
    value.emplace(3);
    const fragile<false> other(4);
    ledger::steps_left = 1;
    EXPECT_THROW(value = other, planned_failure);
    EXPECT_EQ(value->value(), 3) << "a failed assignment changes nothing";
    ledger::steps_left = -1;
}

TEST(Optional, SurvivesFailures)
{
    EXPECT_GT(fail_everywhere([] {
                  optional<fragile<true>> a(1);
                  optional<fragile<true>> b;
                  b = a;
                  a = std::move(b);
                  swap(a, b);
                  b.reset();
                  swap(a, b);
                  a.emplace(5);
                  auto c = a;
                  auto d = std::move(c);
              }),
              8);
}

TEST(Optional, HoldsTypesThatTakeEverything)
{
    optional<std::any> any = std::any(5);
    optional<std::any> copy = any;
    const optional<std::any> constant = copy;
    optional<std::any> again = constant;
    EXPECT_EQ(std::any_cast<int>(*again), 5);
    again = std::any(std::string("x"));
    EXPECT_EQ(std::any_cast<std::string>(*again), "x");
    optional<optional<int>> nested = optional<int>(none);
    EXPECT_TRUE(nested.has_value() && !nested->has_value());
    nested = none;
    EXPECT_FALSE(nested.has_value());
    const optional<long> converted = optional<int>(4);
    EXPECT_EQ(*converted, 4);
    optional<const int> constant_number = 5;
    EXPECT_EQ(*constant_number, 5);
}

TEST(CompactOptional, UsesOneValueAsEmpty)
{
    compact_optional<double> number;
    EXPECT_FALSE(number.has_value());
    number = 2.5;
    EXPECT_EQ(*number, 2.5);
    number = std::numeric_limits<double>::infinity();
    EXPECT_TRUE(number.has_value());
    number = std::nan("5");
    EXPECT_FALSE(number.has_value()) << "every NaN is empty";
    number = -std::nan("");
    EXPECT_FALSE(number.has_value());
    EXPECT_EQ(number.value_or(1), 1.0);
    EXPECT_THROW(static_cast<void>(number.value()), kit::no_value);
    EXPECT_FALSE(compact_optional<float>().has_value());
    EXPECT_TRUE(compact_optional<float>(-0.0f).has_value());
    EXPECT_FALSE(compact_optional<long double>().has_value());
    EXPECT_TRUE(compact_optional<long double>(1).has_value());

    using position = compact_optional<int, kit::value_is_empty<-1>>;
    static_assert(sizeof(position) == sizeof(int));
    position found = 0;
    EXPECT_TRUE(found.has_value());
    EXPECT_EQ(*found.apply([](int value) { return value + 1; }), 1);
    found = -1;
    EXPECT_FALSE(found.has_value());
    found.emplace(7);
    EXPECT_EQ(*found, 7);
    found = none;
    EXPECT_TRUE(found == none);

    struct empty_text {
        static std::string empty_value() { return "?"; }
        static bool is_empty(const std::string& text) { return text == "?"; }
    };
    compact_optional<std::string, empty_text> text;
    EXPECT_FALSE(text.has_value());
    text = std::string("a");
    EXPECT_EQ(text->size(), 1u);
    compact_optional<std::string, empty_text> copy = text;
    EXPECT_TRUE(copy == text);
}

TEST(Optional, ComparesLikeTheStandardOptional)
{
    const std::vector<optional<int>> own{none, 1, 2};
    const std::vector<std::optional<int>> standard{std::nullopt, 1, 2};
    for (std::size_t a = 0; a < 3; ++a) {
        for (std::size_t b = 0; b < 3; ++b) {
            EXPECT_EQ(own[a] == own[b], standard[a] == standard[b]);
            EXPECT_EQ(own[a] < own[b], standard[a] < standard[b]);
            EXPECT_EQ(own[a] >= own[b], standard[a] >= standard[b]);
        }
        EXPECT_EQ(own[a] == none, standard[a] == std::nullopt);
        EXPECT_EQ(own[a] > none, standard[a] > std::nullopt);
        EXPECT_EQ(own[a] < 2, standard[a] < 2);
        EXPECT_EQ(2 > own[a], 2 > standard[a]);
        EXPECT_EQ(1 == own[a], 1 == standard[a]);
    }
    int one = 1;
    EXPECT_TRUE(optional<int&>(one) == optional<int>(1)) << "references are compared by their objects";
    EXPECT_TRUE(compact_optional<double>(1.0) == optional<int>(1));
    EXPECT_EQ(std::hash<optional<int>>{}(5), std::hash<int>{}(5));
}

TEST(Optional, IsPrinted)
{
    std::ostringstream out;
    int one = 1;
    out << optional(5) << ' ' << optional<int>() << ' ' << compact_optional<double>(2.5) << ' ' << optional<int&>(one) << std::setw(6) << optional<int>()
        << std::setw(3) << optional(std::uint8_t{7});
    EXPECT_EQ(out.str(), "5 none 2.5 1  none  7");
}

constexpr bool constant()
{
    optional<int> value;
    if (value)
        return false;
    value = 5;
    optional<int> copy = value;
    value.reset();
    copy.emplace(6);
    *copy.apply([](int& number) -> int& { return number; }) = 7;
    std::optional<int> standard;
    static_cast<void>(standard);
    return *copy == 7 && !value && copy.and_then([](int number) { return optional(number + 1); }) == 8;
}
static_assert(constant());
static_assert(!compact_optional<double>() && *compact_optional<double>(1.0) == 1.0);

} // namespace
