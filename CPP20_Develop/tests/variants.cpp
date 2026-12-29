#include "support.hpp"

#include <kit/compare.hpp>
#include <kit/hash.hpp>
#include <kit/stream.hpp>
#include <kit/variant.hpp>

#include <gtest/gtest.h>

#include <any>
#include <iomanip>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <variant>

using kit::get;
using kit::get_if;
using kit::holds;
using kit::variant;

namespace {

static_assert(sizeof(variant<int, char>) == 8 && sizeof(variant<double, char>) == 16 && sizeof(variant<char>) == 2);
static_assert(std::is_trivially_copyable_v<variant<int, char>> && std::is_trivially_destructible_v<variant<int, double>>);
static_assert(!std::is_copy_constructible_v<variant<only_moves, int>> && std::is_nothrow_move_constructible_v<variant<only_moves, int>>);
static_assert(!std::is_nothrow_move_constructible_v<variant<fragile<true>, int>> && !std::is_nothrow_move_assignable_v<variant<fragile<true>, int>>);
static_assert(!std::is_default_constructible_v<variant<no_default, int>> && std::is_default_constructible_v<variant<int, no_default>>);
static_assert(!std::is_constructible_v<variant<int, int>, int>, "not clear which one");
static_assert(!std::is_constructible_v<variant<std::string>, int> && !std::is_constructible_v<variant<int>, double>, "no narrowing");

template <class T> class VariantOf : public testing::Test {};
using element_types = testing::Types<std::string, wide_aligned, only_moves, fragile<false>, fragile<true>>;
TYPED_TEST_SUITE(VariantOf, element_types);

TYPED_TEST(VariantOf, BehavesLikeTheStandardVariant)
{
    using T = TypeParam;
    std::mt19937 random(9);
    {
        variant<int, T, double, T> own[3];
        std::variant<int, T, double, T> standard[3];
        for (int round = 0; round < 20000; ++round) {
            const std::size_t a = random() % 3;
            const std::size_t b = random() % 3;
            const int number = static_cast<int>(random() % 100);
            switch (random() % 9) {
            case 0: own[a] = number, standard[a] = number; break;
            case 1: own[a] = number + 0.5, standard[a] = number + 0.5; break;
            case 2: own[a].template emplace<1>(make<T>(number)), standard[a].template emplace<1>(make<T>(number)); break;
            case 3: own[a].template emplace<3>(make<T>(number)), standard[a].template emplace<3>(make<T>(number)); break;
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
                auto moved(std::move(own[a]));
                auto standard_moved(std::move(standard[a]));
                own[b] = std::move(moved), standard[b] = std::move(standard_moved);
                break;
            }
            default:
                if constexpr (std::is_copy_constructible_v<T>) {
                    auto copy(own[a]);
                    EXPECT_TRUE(copy == own[a]);
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                ASSERT_EQ(own[i].position(), standard[i].index());
                ASSERT_TRUE(own[i].visit([&](const auto& value) {
                    return std::visit([&](const auto& expected) {
                        if constexpr (std::is_same_v<decltype(value), decltype(expected)>)
                            return value == expected;
                        else
                            return false;
                    }, standard[i]);
                }));
            }
        }
    }
    EXPECT_EQ(ledger::living, 0);
}

TEST(Variant, TakesValues)
{
    variant<std::string, bool, int> value = "text";
    EXPECT_TRUE(holds<std::string>(value)) << "a literal is no truth value";
    value = true;
    EXPECT_TRUE(holds<bool>(value));
    value = 5;
    EXPECT_EQ(get<int>(value), 5);
    EXPECT_EQ(*get_if<2>(value), 5);
    EXPECT_EQ(get_if<bool>(value), nullptr);
    EXPECT_THROW(static_cast<void>(get<bool>(value)), kit::wrong_alternative);
    EXPECT_THROW(static_cast<void>(get<0>(std::as_const(value))), kit::wrong_alternative);
    const std::string taken = get<std::string>(variant<int, std::string>(std::string("abc")));
    EXPECT_EQ(taken, "abc");
    variant<std::string, int> in_place(std::in_place_type<std::string>, std::size_t{3}, 'x');
    EXPECT_EQ(get<0>(in_place), "xxx");
    variant<int, std::any> any = std::any(1);
    variant<int, std::any> copy = any;
    const auto constant = copy;
    auto again = constant;
    EXPECT_EQ(again.position(), 1u);
    variant<const int, char> constant_alternative = 'x';
    EXPECT_TRUE(holds<char>(constant_alternative));
}

TEST(Variant, CreatesOnlyTheValue)
{
    {
        const variant<fragile<false>, std::string> value = "text";
        EXPECT_EQ(ledger::living, 0) << "no object of the first alternative";
        const variant<fragile<false>, std::string> first;
        EXPECT_EQ(first.position(), 0u);
        EXPECT_EQ(get<0>(first).value(), 0);
    }
    EXPECT_EQ(ledger::living, 0);
}

int plain_function(int number) { return number; }
TEST(Variant, IsVisited)
{
    variant<int, std::string, only_moves> value = 5;
    const auto size = [&] { return value.visit(plain_function, [](const std::string& text) { return static_cast<int>(text.size()); }, [](const only_moves&) { return -1; }); };
    EXPECT_EQ(size(), 5);
    value = "abc";
    EXPECT_EQ(size(), 3);
    value.visit([](auto& each) {
        if constexpr (std::is_same_v<decltype(each), std::string&>)
            each += "d";
    });
    EXPECT_EQ(get<std::string>(value), "abcd");
    value = only_moves(8);
    const std::unique_ptr<int> taken =
        std::move(value).visit([](int) { return std::unique_ptr<int>(); }, [](std::string&&) { return std::unique_ptr<int>(); }, [](only_moves&& each) { return std::move(each.value); });
    EXPECT_EQ(*taken, 8);
    // The result can be a reference.
    variant<int, long> number = 3;
    static_assert(std::is_same_v<decltype(number.visit([&](auto&) -> int& { return get<0>(number); })), int&>);
    // Several at once.
    const variant<int, char> a = 'a';
    const variant<int, double> b = 2.5;
    EXPECT_EQ(kit::visit([](auto x, auto y) { return std::to_string(sizeof(x)) + std::to_string(sizeof(y)); }, a, b), "18");
    EXPECT_EQ(kit::visit([](auto... all) { return sizeof...(all); }, a, b, a), 3u);
}

// Needs no destructor, and only its copy can fail.
struct copy_fails {
    int value;
    explicit copy_fails(int number) : value(number) {}
    copy_fails(const copy_fails& other) : value(other.value) { ledger::step(); }
    copy_fails(copy_fails&&) noexcept = default;
    copy_fails& operator=(const copy_fails&) = default;
    copy_fails& operator=(copy_fails&&) noexcept = default;
};
static_assert(std::is_trivially_destructible_v<variant<int, copy_fails>>);
TEST(Variant, KeepsTheOldValueIfACopyFails)
{
    const auto check = [](auto old, const auto& other) {
        ledger::steps_left = 1;
        EXPECT_THROW(old = other, planned_failure);
        EXPECT_TRUE(holds<int>(old) && get<int>(old) == 7);
        old = other;
        EXPECT_EQ(old.position(), other.position());
    };
    check(variant<int, copy_fails>(7), variant<int, copy_fails>(std::in_place_index<1>, 8));
    check(variant<int, fragile<false>>(7), variant<int, fragile<false>>(std::in_place_index<1>, 8));
}

TEST(Variant, KnowsThatItHasNoValue)
{
    variant<fragile<true>, int, std::string> value = "old";
    ledger::steps_left = 1;
    EXPECT_THROW(value.emplace<0>(4), planned_failure);
    EXPECT_TRUE(value.is_valueless());
    EXPECT_EQ(value.position(), kit::not_found);
    EXPECT_THROW(value.visit([](const auto&) {}), kit::wrong_alternative);
    EXPECT_THROW(static_cast<void>(get<1>(value)), kit::wrong_alternative);
    EXPECT_EQ(get_if<1>(value), nullptr);
    EXPECT_FALSE(holds<int>(value));
    auto copy = value;
    EXPECT_TRUE(copy.is_valueless());
    std::ostringstream out;
    out << value;
    EXPECT_EQ(out.str(), "<>");
    EXPECT_TRUE(copy == value);
    value = 5;
    EXPECT_TRUE(copy < value && copy != value);
    value = copy;
    EXPECT_TRUE(value.is_valueless());
    value = 1;
    swap(value, copy);
    EXPECT_TRUE(holds<int>(copy) && value.is_valueless());
    ledger::steps_left = -1;
}

TEST(Variant, KeepsItsValueIfACopyFails)
{
    variant<fragile<false>, std::string> value = "old";
    variant<fragile<false>, std::string> other(std::in_place_index<0>, 5);
    ledger::steps_left = 1;
    EXPECT_THROW(value = other, planned_failure);
    EXPECT_EQ(get<1>(value), "old") << "moving cannot fail, so the copy was made first";
    ledger::steps_left = -1;
}

TEST(Variant, SurvivesFailures)
{
    EXPECT_GT(fail_everywhere([] {
                  variant<int, fragile<true>, fragile<false>> a(std::in_place_index<1>, 1);
                  variant<int, fragile<true>, fragile<false>> b(std::in_place_index<2>, 2);
                  auto c = a;
                  c = b;
                  b = a;
                  a = std::move(c);
                  swap(a, b);
                  a.emplace<1>(3);
                  a = fragile<false>(4);
                  a = 5;
                  b = a;
              }),
              6);
}

TEST(Variant, TakesPartsOfItself)
{
    variant<std::string, std::pair<std::string, int>> value = std::pair(std::string(50, 'a'), 1);
    value = get<1>(value).first;
    EXPECT_EQ(get<0>(value), std::string(50, 'a'));
    variant<int, std::array<int, 3>> numbers = std::array{4, 5, 6};
    numbers = get<1>(numbers)[2];
    EXPECT_EQ(get<0>(numbers), 6);
    struct owner {
        std::unique_ptr<int> number;
        owner(int start) : number(std::make_unique<int>(start)) {}
    };
    variant<int, owner> pointer(std::in_place_index<1>, 7);
    pointer = *get<1>(pointer).number;
    EXPECT_EQ(get<0>(pointer), 7) << "a value that the old alternative owns";
}

// A value that owns other variants, like a part of an expression.
struct branch;
using expression = variant<int, std::unique_ptr<branch>, std::string, std::shared_ptr<branch>>;
struct branch {
    expression left;
    expression right;
};
TEST(Variant, TakesWhatItOwns)
{
    expression all = std::make_unique<branch>(std::string(50, 'l'), std::make_unique<branch>(1, 2));
    all = std::move(get<1>(all)->left);
    EXPECT_EQ(get<std::string>(all), std::string(50, 'l'));

    all = std::make_unique<branch>(std::string("left"), std::make_unique<branch>(1, 2));
    all = std::move(get<1>(all)->right);
    EXPECT_EQ(get<int>(get<1>(all)->right), 2);
    all = std::move(get<1>(all)->right);
    EXPECT_EQ(get<int>(all), 2);

    struct shared_branch;
    using shared = variant<int, std::shared_ptr<shared_branch>, std::string>;
    struct shared_branch {
        shared next;
    };
    shared tree = std::make_shared<shared_branch>(std::string(50, 'n'));
    tree = get<1>(tree)->next; // copies
    EXPECT_EQ(get<2>(tree), std::string(50, 'n'));
    tree = std::make_shared<shared_branch>(7);
    tree = get<1>(tree)->next;
    EXPECT_EQ(get<0>(tree), 7);
}

TEST(Variant, ComparesLikeTheStandardVariant)
{
    const variant<int, char> own[] = {1, 2, 'a', 'b'};
    const std::variant<int, char> standard[] = {1, 2, 'a', 'b'};
    for (std::size_t a = 0; a < 4; ++a)
        for (std::size_t b = 0; b < 4; ++b) {
            EXPECT_EQ(own[a] == own[b], standard[a] == standard[b]);
            EXPECT_EQ(own[a] < own[b], standard[a] < standard[b]);
            EXPECT_EQ(own[a] >= own[b], standard[a] >= standard[b]);
        }
    using hash = std::hash<variant<int, int>>;
    EXPECT_NE(hash{}(variant<int, int>(std::in_place_index<0>, 1)), hash{}(variant<int, int>(std::in_place_index<1>, 1)));
}

TEST(Variant, IsPrinted)
{
    std::ostringstream out;
    out << variant<int, std::string>(4) << std::setw(6) << variant<int, std::string>("a");
    EXPECT_EQ(out.str(), "<4>   <a>");
}

template <std::size_t... Positions> auto many(std::index_sequence<Positions...>)
{
    return variant<std::integral_constant<std::size_t, Positions>...>(std::in_place_index<sizeof...(Positions) - 1>);
}
TEST(Variant, CanHaveManyAlternatives)
{
    const auto value = many(std::make_index_sequence<300>{});
    EXPECT_EQ(value.position(), 299u);
    EXPECT_EQ(value.visit([](auto each) { return each(); }), 299u);
    static_assert(sizeof(value) == 4);
    static_assert(sizeof(many(std::make_index_sequence<254>{})) == 2);
}

constexpr bool constant()
{
    variant<int, char, double> value;
    value = 2.5;
    auto copy = value;
    value = 'c';
    swap(copy, value);
    return holds<double>(value) && get<char>(copy) == 'c' && value.visit([](auto each) { return sizeof(each); }) == 8 && copy < value;
}
static_assert(constant());

} // namespace
