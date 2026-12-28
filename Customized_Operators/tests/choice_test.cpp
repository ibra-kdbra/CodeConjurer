// match, when, then, otherwise
#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <opword/opword.hpp>

namespace {

using namespace opword::words;
using namespace std::string_literals;

int one() { return 1; }
double two_and_a_half() { return 2.5; }
std::string text_a() { return "the text of a, too long for a small buffer"; }
std::string text_b() { return "the text of b, too long for a small buffer"; }

std::string size(int n)
{
    return match(n)
        |when| 0            |then| [] { return "none"s; }
        |when| 1 |when| 2   |then| [] { return "few"s; }
        |otherwise|                [] { return "many"s; };
}

TEST(Choice, Example)
{
    EXPECT_EQ(size(0), "none");
    EXPECT_EQ(size(1), "few");
    EXPECT_EQ(size(2), "few");
    EXPECT_EQ(size(3), "many");
}

TEST(Choice, Table)
{
    int const n = 0;
    auto const hit = match(n) |when| 0 |then| one |when| 1 |then| two_and_a_half;
    static_assert(std::is_same_v<decltype(hit.value()), double const&>);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(*hit, 1.0);

    auto const all = match(n) |when| 0 |then| one |otherwise| two_and_a_half;
    static_assert(std::is_same_v<decltype(all), double const>);
    EXPECT_EQ(all, 1.0);
    EXPECT_EQ((match(5) |when| 0 |then| one |otherwise| two_and_a_half), 2.5);

    std::string const text = match(n) |when| 5 |then| text_a |otherwise| text_b;
    EXPECT_EQ(text, text_b());

    auto const strings = match(n) |when| 0 |then| text_a;
    EXPECT_EQ(strings->size(), text_a().size());

    auto const answer = match(n) |when| 0 |then| [] { return 42; };
    auto copy(answer);
    EXPECT_EQ(copy.value(), 42);
    auto const nothing = match(n) |when| 1 |then| [] { return 42; };
    auto empty_copy(nothing);
    EXPECT_FALSE(empty_copy.has_value());
}

TEST(Choice, InConstantExpressions)
{
    static constexpr int n = 2;
    static_assert((match(n) |when| 1 |then| [] { return 10; } |when| 2 |then| [] { return 20; }
                            |otherwise| [] { return 30; }) == 20);
    constexpr auto found = match(n) |when| 2 |then| [] { return 'x'; };
    static_assert(found && *found == 'x');
}

TEST(Choice, OnlyOneFunctionRunsAndTheSearchStops)
{
    int compared = 0;
    int calls = 0;
    auto const equals = [&](int wanted) {
        return [&compared, wanted](int v) { return ++compared, v == wanted; };
    };
    auto const call = [&](int result) { return [&calls, result] { return ++calls, result; }; };
    EXPECT_EQ((match(2) |when| equals(1) |then| call(10) |when| equals(2) |when| equals(3) |then| call(20)
                        |when| equals(2) |then| call(30) |otherwise| call(40)),
              20);
    EXPECT_EQ(compared, 2);
    EXPECT_EQ(calls, 1);
    compared = calls = 0;
    EXPECT_EQ((match(9) |when| equals(1) |then| call(10) |when| equals(2) |then| call(20) |otherwise| call(40)), 40);
    EXPECT_EQ(compared, 2);
    EXPECT_EQ(calls, 1);
    auto const none = match(9) |when| equals(1) |then| call(10);
    EXPECT_FALSE(none);
    EXPECT_EQ(calls, 1);
}

struct function_object {
    int operator()() const { return 5; }
};
struct once_only {
    std::unique_ptr<int> value;
    int operator()() && { return *value; }
};

TEST(Choice, EverythingThatCanBeCalled)
{
    int counter = 0;
    auto named = [&counter] { return ++counter; };
    auto const constant = [] { return 2; };
    auto changing = [n = 10]() mutable { return ++n; };
    function_object const object;
    std::function<int()> const function = one;
    int (*const pointer)() = &one;
    auto const pick = [&](int n) {
        return match(n) |when| 0 |then| named |when| 1 |then| constant |when| 2 |then| changing |when| 3 |then| one
                        |when| 4 |then| pointer |when| 5 |then| object |when| 6 |then| function
                        |when| 7 |then| once_only{std::make_unique<int>(77)} |when| 8 |then| &one
                        |otherwise| [p = std::make_unique<int>(99)] { return *p; };
    };
    EXPECT_EQ(pick(0), 1);
    EXPECT_EQ(pick(1), 2);
    EXPECT_EQ(pick(2), 11);
    EXPECT_EQ(pick(2), 12);
    EXPECT_EQ(pick(3), 1);
    EXPECT_EQ(pick(4), 1);
    EXPECT_EQ(pick(5), 5);
    EXPECT_EQ(pick(6), 1);
    EXPECT_EQ(pick(7), 77);
    EXPECT_EQ(pick(8), 1);
    EXPECT_EQ(pick(9), 99);
}

TEST(Choice, FunctionsThatTakeTheValue)
{
    std::string const name = "abc";
    EXPECT_EQ((match(name) |when| "abc"s |then| [](std::string const& s) { return s.size(); }
                           |otherwise| [] { return std::size_t(0); }),
              3U);
    EXPECT_EQ((match(7) |when| 0 |then| one |otherwise| [](int n) { return n * 2; }), 14);
}

TEST(Choice, ConditionsAndSets)
{
    auto const sign = [](int n) {
        return match(n) |when| [](int v) { return v < 0; } |then| [] { return "negative"; }
                        |when| one_of(0, 1) |then| [] { return "tiny"; }
                        |when| [](int v) { return v <in> std::vector<int>({10, 20}); } |then| [] { return "round"; }
                        |otherwise| [] { return "other"; };
    };
    EXPECT_STREQ(sign(-5), "negative");
    EXPECT_STREQ(sign(1), "tiny");
    EXPECT_STREQ(sign(20), "round");
    EXPECT_STREQ(sign(5), "other");
    EXPECT_TRUE(match(-1) |when| 4294967295u |then| [] { return false; } |otherwise| [] { return true; });
    char const* const text = "ab";
    EXPECT_EQ((match(text) |when| "x" |then| one |when| std::string("ab") |then| [] { return 2; }
                           |otherwise| [] { return 3; }),
              2);
}

// ---------------------------------------------------------------------------------------------------------------------
// Types of the result

template <class First, class Second, class Third>
using type_of = decltype(match(1) |when| 1 |then| std::declval<First (&)()>() |when| 2 |then|
                         std::declval<Second (&)()>() |otherwise| std::declval<Third (&)()>());

struct base {
    int value = 1;
};
struct derived : base {};

TEST(ChoiceResult, Types)
{
    static_assert(std::is_same_v<type_of<int, int, int>, int>);
    static_assert(std::is_same_v<type_of<int, long, short>, long>);
    static_assert(std::is_same_v<type_of<char const*, char const*, std::string>, std::string>);
    static_assert(std::is_same_v<type_of<int&, int&, int&>, int&>);
    static_assert(std::is_same_v<type_of<int&, int const&, int&>, int const&>);
    static_assert(std::is_same_v<type_of<int&, int&, int>, int>);
    static_assert(std::is_same_v<type_of<int&, double&, int&>, double>);
    static_assert(std::is_same_v<type_of<int&&, int&&, int&&>, int>);
    static_assert(std::is_same_v<type_of<int const, int, int const&>, int>);
    static_assert(std::is_same_v<type_of<void, void, void>, void>);
    static_assert(std::is_same_v<type_of<derived*, base*, std::nullptr_t>, base*>);
    static_assert(std::is_same_v<type_of<std::unique_ptr<int>, std::unique_ptr<int>, std::nullptr_t>,
                                 std::unique_ptr<int>>);
}

// The common type of a string and a view is the view, which would refer to a string that is gone.
TEST(ChoiceResult, StringsAndViewsGiveAString)
{
    using std::string;
    using std::string_view;
    static_assert(std::is_same_v<type_of<string, string_view, string_view>, string>);
    static_assert(std::is_same_v<type_of<string_view, char const*, string>, string>);
    static_assert(std::is_same_v<type_of<string_view const&, string, string&>, string>);
    static_assert(std::is_same_v<type_of<string&, string_view, string&>, string_view>);  // the string lives on
    auto const pick = [](int n) {
        return match(n) |when| 0 |then| text_a |when| 1 |then| [] { return string_view("a view"); }
                        |otherwise| [] { return "a literal"; };
    };
    EXPECT_EQ(pick(0), text_a());
    EXPECT_EQ(pick(1), "a view");
    EXPECT_EQ(pick(2), "a literal");
    auto const stored = match(0) |when| 1 |then| [] { return string_view("a view"); } |when| 0 |then| text_b;
    EXPECT_EQ(stored.value(), text_b());
}

// The result of a comparison may refer to the variables of the function, so only its truth value is taken.
TEST(ChoiceResult, ComparisonsAreTruthValues)
{
    auto const inside = [](int n) {
        return match(n) |when| 0 |then| [](int v) { return v <is> 0; } |otherwise| [](int v) { return 5 <lt> v <lt> 9; };
    };
    static_assert(std::is_same_v<decltype(inside(1)), bool>);
    EXPECT_TRUE(inside(0));
    EXPECT_TRUE(inside(7));
    EXPECT_FALSE(inside(1));
    auto const stored = match(1) |when| 1 |then| [](int v) { return v <is> 2; };
    static_assert(std::is_same_v<decltype(stored.value()), bool const&>);
    EXPECT_TRUE(stored.has_value());
    EXPECT_FALSE(stored.value());
}

TEST(ChoiceResult, References)
{
    int a = 1;
    int b = 2;
    auto const to_a = [&]() -> int& { return a; };
    auto const to_b = [&]() -> int& { return b; };
    auto const to_constant = [&]() -> int const& { return b; };
    (match(0) |when| 0 |then| to_a |otherwise| to_b) = 10;
    (match(1) |when| 0 |then| to_a |otherwise| to_b) = 20;
    EXPECT_EQ(a, 10);
    EXPECT_EQ(b, 20);
    int const* const c = &(match(0) |when| 0 |then| to_a |otherwise| to_constant);
    EXPECT_EQ(c, &a);
    int& d = match(0) |when| 0 |then| to_a |otherwise| to_b;
    EXPECT_EQ(&d, &a);

    auto const found = match(0) |when| 0 |then| to_a |when| 1 |then| to_b;
    *found = 30;
    EXPECT_EQ(a, 30);
    EXPECT_EQ(&found.value(), &a);
    auto const missing = match(5) |when| 0 |then| to_a;
    EXPECT_FALSE(missing.has_value());
    EXPECT_THROW(static_cast<void>(missing.value()), std::bad_optional_access);
    EXPECT_EQ(missing.value_or(7), 7);
    // The reference becomes `const` or a value when a later branch asks for it, and the earlier hit stays.
    auto const wider = match(0) |when| 0 |then| to_a |when| 1 |then| to_constant |when| 2 |then| two_and_a_half;
    EXPECT_EQ(wider.value(), 30.0);
}

TEST(ChoiceResult, Nothing)
{
    int calls = 0;
    auto const count = [&] { ++calls; };
    auto const ran = match(1) |when| 1 |then| count |when| 2 |then| count;
    EXPECT_TRUE(ran);
    EXPECT_TRUE(ran.has_value());
    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(match(3) |when| 1 |then| count);
    EXPECT_EQ(calls, 1);
    match(3) |when| 1 |then| count |otherwise| [&] { calls = 100; };
    EXPECT_EQ(calls, 100);
    match(1) |when| 1 |then| count |otherwise| [&] { calls = 0; };
    EXPECT_EQ(calls, 101);
    if (match(1) |when| 2 |then| count)
        FAIL();
}

[[noreturn]] int throws() { throw std::runtime_error("from the branch"); }

TEST(ChoiceResult, BranchesThatNeverReturn)
{
    auto const pick = [](int n) {
        return match(n) |when| 0 |then| never([] { throw std::out_of_range("zero"); })
                        |when| 1 |then| text_a
                        |when| 2 |then| never(throws)
                        |otherwise| never([](int v) { throw std::invalid_argument(std::to_string(v)); });
    };
    static_assert(std::is_same_v<decltype(pick(1)), std::string>);
    EXPECT_EQ(pick(1), text_a());
    EXPECT_THROW(static_cast<void>(pick(0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(pick(2)), std::runtime_error);
    EXPECT_THROW(static_cast<void>(pick(3)), std::invalid_argument);
    auto const fail = never(throws);
    EXPECT_EQ((match(1) |when| 1 |then| one |otherwise| fail), 1);
    EXPECT_THROW((match(1) |when| 1 |then| fail |otherwise| fail), std::runtime_error);
    EXPECT_THROW(static_cast<void>(match(1) |when| 1 |then| fail), std::runtime_error);
    EXPECT_NO_THROW(static_cast<void>(match(1) |when| 2 |then| fail));
}

TEST(ChoiceResultDeathTest, NeverMeansNever)
{
    testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_DEATH(static_cast<void>(match(1) |when| 1 |then| never([] {}) |otherwise| one), "");
}

TEST(ChoiceResult, ExceptionsPassThrough)
{
    EXPECT_THROW(static_cast<void>(match(1) |when| 1 |then| throws |otherwise| one), std::runtime_error);
}

// ---------------------------------------------------------------------------------------------------------------------
// The object without |otherwise|

TEST(ChoiceObject, AccessAndDefault)
{
    auto hit = match(1) |when| 1 |then| text_a;
    auto const miss = match(2) |when| 1 |then| text_a;
    EXPECT_TRUE(hit);
    EXPECT_FALSE(miss);
    EXPECT_EQ(*hit, text_a());
    EXPECT_EQ(hit.value(), text_a());
    EXPECT_EQ(hit->front(), 't');
    hit->push_back('!');
    EXPECT_EQ(hit.value(), text_a() + "!");
    EXPECT_THROW(static_cast<void>(miss.value()), std::exception);
    EXPECT_EQ(miss.value_or("default"), "default");
    EXPECT_EQ(hit.value_or("default"), text_a() + "!");
    std::string const moved = *std::move(hit);
    EXPECT_EQ(moved, text_a() + "!");
    std::optional<std::string> const as_optional = miss;
    EXPECT_FALSE(as_optional.has_value());
    EXPECT_EQ((match(1) |when| 1 |then| text_a).as_optional(), std::optional<std::string>(text_a()));
}

TEST(ChoiceObject, CopyMoveAssignCompare)
{
    auto const make = [](int n) { return match(n) |when| 1 |then| text_a |when| 2 |then| text_b; };
    auto const a = make(1);
    auto b = make(2);
    auto const none = make(3);
    EXPECT_TRUE(a == a);
    EXPECT_TRUE(a != b);
    EXPECT_TRUE(none == make(4));
    EXPECT_TRUE(a != none);
    EXPECT_TRUE(none != a);
    EXPECT_FALSE(none == a);
    EXPECT_TRUE(a == text_a());
    EXPECT_TRUE(text_b() == b);
    EXPECT_TRUE(b != text_a());
    EXPECT_TRUE(none != text_a());
    b = a;
    EXPECT_TRUE(a == b);
    EXPECT_EQ(b.value(), text_a());
    b = none;
    EXPECT_FALSE(b.has_value());
    b = make(2);
    EXPECT_EQ(b.value(), text_b());
    auto const moved = std::move(b);
    EXPECT_EQ(moved.value(), text_b());
    opword::maybe<std::string> stored;
    EXPECT_FALSE(stored);
    stored = make(1);
    EXPECT_EQ(stored.value(), text_a());
    EXPECT_TRUE((match(1) |when| 1 |then| one) == (match('x') |when| 'x' |then| [] { return 1L; }));
    EXPECT_TRUE((match(1) |when| 1 |then| [] {}) == (match(5) |when| 5 |then| [] {}));
}

TEST(ChoiceObject, DoesNotDependOnTheMatchedValue)
{
    auto const make = [] {
        auto value = std::make_unique<std::string>("abc");
        return match(*value) |when| "abc" |then| [](std::string const& s) { return s + "!"; };
    };
    auto const result = make();
    auto const copy = result;
    EXPECT_EQ(copy.value(), "abc!");
}

TEST(ChoiceObject, MatchedValueIsNotCopied)
{
    auto const pointer = std::make_unique<int>(3);
    EXPECT_EQ((match(pointer) |when| nullptr |then| [] { return 0; } |otherwise| [](auto const& p) { return *p; }), 3);
    auto const moved = match(std::make_unique<int>(4)) |when| [](auto const& p) { return *p == 4; } |then|
                       [](std::unique_ptr<int> p) { return p; } |otherwise| [] { return nullptr; };
    EXPECT_EQ(*moved, 4);
}

TEST(ChoiceObject, NestedChoices)
{
    auto const pick = [](int a, int b) {
        return match(a) |when| 1 |then| [&] { return match(b) |when| 1 |then| one |otherwise| [] { return 2; }; }
                        |otherwise| [] { return 3; };
    };
    EXPECT_EQ(pick(1, 1), 1);
    EXPECT_EQ(pick(1, 5), 2);
    EXPECT_EQ(pick(5, 5), 3);
}

// In a constant expression the compiler refuses to look at a result that does not exist.
constexpr auto one_if_equal(int a, int b)
{
    return match(a) |when| b |then| [] { return 1; };
}
static_assert(one_if_equal(1, 1) == one_if_equal(2, 2));
static_assert(one_if_equal(1, 1) != one_if_equal(1, 2));
static_assert(one_if_equal(1, 2) != one_if_equal(1, 1));
static_assert(one_if_equal(1, 2) == one_if_equal(2, 1));
static_assert(one_if_equal(1, 2) != 1);
static_assert(1 != one_if_equal(1, 2));

}  // namespace
