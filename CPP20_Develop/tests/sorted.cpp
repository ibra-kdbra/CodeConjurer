#include "support.hpp"

#include <kit/compare.hpp>
#include <kit/sorted.hpp>

#include <gtest/gtest.h>

#include <functional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using kit::none;
using kit::sorted_set;
using kit::sorted_view;

namespace {

static_assert(!std::is_copy_constructible_v<sorted_set<only_moves>> && std::is_nothrow_move_constructible_v<sorted_set<only_moves>>);
static_assert(std::is_same_v<decltype(std::declval<sorted_set<int>&>()[0]), const int&>, "values cannot be changed inside of the set");

template <class Set, class Standard> void expect_same(const Set& own, const Standard& standard)
{
    ASSERT_EQ(own.size(), standard.size());
    ASSERT_EQ(own.empty(), standard.empty());
    std::size_t position = 0;
    for (const auto& each : standard)
        ASSERT_TRUE(own[position++] == each);
}

template <class T> class SortedSetOf : public testing::Test {};
using element_types = testing::Types<int, std::string, wide_aligned, only_moves, fragile<false>, fragile<true>>;
TYPED_TEST_SUITE(SortedSetOf, element_types);

template <class T, class Less> void compare_with_standard_set(unsigned seed)
{
    constexpr bool can_copy = std::is_copy_constructible_v<T>;
    std::mt19937 random(seed);
    sorted_set<T, Less> own;
    std::set<T, Less> standard;
    for (int round = 0; round < 4000; ++round) {
        const int number = static_cast<int>(random() % 60);
        std::vector<T> several;
        std::set<T, Less> others;
        for (std::size_t i = random() % 8; i > 0; --i) {
            const int other = static_cast<int>(random() % 60);
            several.push_back(make<T>(other));
            others.insert(make<T>(other));
        }
        switch (random() % 12) {
        case 0:
        case 1:
        case 2: {
            const auto result = own.insert(make<T>(number));
            const auto expected = standard.insert(make<T>(number));
            EXPECT_EQ(result.is_new, expected.second);
            EXPECT_EQ(result.position, static_cast<std::size_t>(std::distance(standard.begin(), expected.first)));
            break;
        }
        case 3:
        case 4: EXPECT_EQ(own.erase(make<T>(number)), standard.erase(make<T>(number)) == 1); break;
        case 5:
            if (!own.empty()) {
                const std::size_t position = random() % own.size();
                own.erase_at(position);
                standard.erase(std::next(standard.begin(), static_cast<std::ptrdiff_t>(position)));
            }
            break;
        case 6:
            own.insert_many(kit::moving(several));
            standard.merge(others);
            break;
        case 7:
            if constexpr (can_copy) {
                own.insert_many(several);
                standard.insert(several.begin(), several.end());
            }
            break;
        case 8: {
            sorted_set<T, Less> other(kit::moving(several));
            expect_same(other, others);
            if constexpr (can_copy) {
                if (round % 2 == 0) {
                    const auto both = merged(own, other);
                    own.merge(other);
                    EXPECT_TRUE(both == own);
                    expect_same(other, others);
                } else {
                    own.merge(std::move(other));
                }
            } else {
                own.merge(std::move(other));
            }
            standard.merge(others);
            break;
        }
        case 9:
            if (random() % 10 == 0) {
                own.clear();
                standard.clear();
            }
            own.reserve(random() % 100);
            break;
        case 10:
            if constexpr (can_copy) {
                sorted_set<T, Less> copy = own;
                copy.erase(make<T>(number));
                copy.insert(make<T>(100));
                own = sorted_set<T, Less>(own.all());
            }
            own.shrink_to_fit();
            break;
        default: {
            const auto& constant = own;
            const auto view = constant.view();
            const T key = make<T>(number);
            const auto expected = standard.find(key);
            EXPECT_EQ(constant.contains(key), expected != standard.end());
            EXPECT_EQ(view.contains(key), expected != standard.end());
            EXPECT_EQ(view.lower_position(key), static_cast<std::size_t>(std::distance(standard.begin(), standard.lower_bound(key))));
            EXPECT_EQ(constant.position_of(key).value_or(999), expected == standard.end() ? 999 : view.lower_position(key));
            const auto found = constant.find(key);
            EXPECT_TRUE(!found || *found == key);
        }
        }
        expect_same(own, standard);
        if (testing::Test::HasFatalFailure())
            return;
    }
}
TYPED_TEST(SortedSetOf, BehavesLikeTheStandardSet)
{
    using T = TypeParam;
    compare_with_standard_set<T, std::less<>>(1);
    if constexpr (requires(const T& a) { a > a; })
        compare_with_standard_set<T, std::greater<>>(2);
    EXPECT_EQ(ledger::living, 0);
}

TEST(SortedSet, MergesWithoutCountingTwice)
{
    const sorted_set a(5, 1, 7);
    const sorted_set b(3, 7, 9);
    const auto both = merged(a, b);
    EXPECT_EQ(both.size(), 5u);
    EXPECT_TRUE(both == sorted_set(1, 3, 5, 7, 9));
    sorted_set changed = a;
    changed.merge(b);
    EXPECT_TRUE(changed == both);
    changed.merge(changed);
    changed.merge(both);
    EXPECT_TRUE(changed == both);
    EXPECT_EQ(a.size(), 3u) << "copies are independent";
}

TEST(SortedSet, FindsWithOtherTypes)
{
    const sorted_set<std::string> names(std::string("pear"), std::string("apple"));
    EXPECT_TRUE(names.contains(std::string_view("pear")));
    EXPECT_TRUE(names.contains("apple"));
    EXPECT_EQ(names.find(std::string_view("pears")), none);
    EXPECT_EQ(names.view().position_of("pear"), 1u);
    EXPECT_EQ(names.lower_position("b"), 1u);
}

struct entry {
    int key;
    std::string text;
    explicit entry(int number, std::string name) : key(number), text(std::move(name)) {}
};
struct by_key {
    bool operator()(const entry& a, const entry& b) const { return a.key < b.key; }
    bool operator()(const entry& a, int b) const { return a.key < b; }
    bool operator()(int a, const entry& b) const { return a < b.key; }
};
TEST(SortedSet, UsesOnlyTheOrder)
{
    // The type has no ==, no < and no default value.
    sorted_set<entry, by_key> set(entry(2, "first"), entry(1, "one"), entry(2, "second"));
    EXPECT_EQ(set.size(), 2u);
    EXPECT_EQ(set.find(2)->text, "first") << "the first of equal values stays";
    const auto result = set.insert(entry(2, "third"));
    EXPECT_FALSE(result.is_new);
    EXPECT_EQ(result.position, 1u);
    sorted_set<entry, by_key> other(entry(2, "other"), entry(3, "three"));
    set.merge(std::move(other));
    EXPECT_TRUE(other.empty());
    EXPECT_EQ(set.find(2)->text, "first") << "own values stay when others are merged";
    EXPECT_TRUE(set.erase(3));
    EXPECT_EQ(set.size(), 2u);
}

TEST(SortedSet, HasAnOrderWithState)
{
    const auto by_distance = [](int center) { return [center](int a, int b) { return std::abs(a - center) < std::abs(b - center); }; };
    using order = decltype(by_distance(0));
    const std::vector<int> numbers{1, 5, 9, 12};
    sorted_set<int, order> set(kit::slice<const int>(numbers), by_distance(10));
    EXPECT_EQ(set[0], 9);
    EXPECT_FALSE(set.insert(11).is_new) << "as far away as 9";
    EXPECT_TRUE(set.view().contains(11));
}

TEST(SortedSet, TakesItsOwnValues)
{
    sorted_set<std::string> set;
    for (int i = 0; i < 100; ++i)
        set.insert(std::string(30, static_cast<char>('a' + i % 26)) + std::to_string(i));
    for (std::size_t i = 0; i < 100; ++i)
        EXPECT_FALSE(set.insert(set[i]).is_new);
    set.insert_many(set.all().first(50));
    EXPECT_EQ(set.size(), 100u);
    const std::string key = set[3];
    EXPECT_TRUE(set.erase(set[3])) << "the key is a value of the set";
    EXPECT_FALSE(set.contains(key));
}

TEST(SortedSet, GivesItsMemory)
{
    kit::growing_array<int> numbers(3, 1, 2, 3);
    const int* const place = numbers.data();
    auto set = sorted_set<int>::from(std::move(numbers));
    EXPECT_EQ(set.data(), place);
    EXPECT_EQ(set.size(), 3u);
    const auto released = set.release();
    EXPECT_EQ(released.data(), place);
    EXPECT_TRUE(set.empty());
    swap(set, set);
    sorted_set<int> moved = std::move(set);
    EXPECT_TRUE(moved.insert(1).is_new);
    EXPECT_THROW(static_cast<void>(moved.at(1)), std::out_of_range);
}

TEST(SortedSet, NeedsFewComparisons)
{
    static long comparisons;
    struct counting_less {
        bool operator()(int a, int b) const { return ++comparisons, a < b; }
    };
    std::mt19937 random(3);
    std::vector<int> numbers(100000);
    for (int& each : numbers)
        each = static_cast<int>(random());
    comparisons = 0;
    sorted_set<int, counting_less> set{kit::slice<const int>(numbers)};
    EXPECT_LT(comparisons, 100000L * 40) << "n * log(n), not n * n";
    comparisons = 0;
    EXPECT_TRUE(set.contains(numbers[0]));
    EXPECT_LE(comparisons, 20);
    comparisons = 0;
    const sorted_set<int, counting_less> again(set.all());
    EXPECT_LT(comparisons, 3 * 100000L) << "values that are already sorted";
}

TEST(SortedSet, StaysAsItWasAfterAFailure)
{
    // The order throws, too (see fragile), at every single comparison.
    const auto check = [](auto type, auto&& change) {
        using T = decltype(type);
        sorted_set<T> set(T(1), T(3), T(5), T(7));
        for (int turn = 1;; ++turn) {
            const sorted_set<T> before = set;
            sorted_set<T> others(T(2), T(3), T(9));
            ledger::steps_left = turn;
            try {
                change(set, others);
                ledger::steps_left = -1;
                return;
            } catch (const planned_failure&) {
                ledger::steps_left = -1;
                ASSERT_TRUE(set == before) << "turn " << turn;
            }
        }
    };
    const auto insert = [](auto& set, auto& others) { set.insert(others[0]); };
    const auto erase = [](auto& set, auto& others) { set.erase(others[1]); };
    const auto merge = [](auto& set, auto& others) { set.merge(others); };
    const auto assign = [](auto& set, auto& others) { set = others; };
    check(fragile<false>(0), insert);
    check(fragile<true>(0), insert);
    check(fragile<false>(0), erase);
    check(fragile<true>(0), erase);
    check(fragile<false>(0), merge);
    check(fragile<true>(0), merge);
    check(fragile<false>(0), assign);
    check(fragile<true>(0), assign);
    EXPECT_EQ(ledger::living, 0);
}

TEST(SortedView, SearchesOtherMemory)
{
    const int numbers[] = {1, 3, 9};
    const sorted_view view(numbers);
    EXPECT_EQ(view.position_of(9), 2u);
    EXPECT_EQ(view.position_of(4), none);
    EXPECT_EQ(view.lower_position(4), 2u);
    EXPECT_EQ(view.size(), 3u);
    const sorted_view<int> nothing;
    EXPECT_EQ(nothing.lower_position(1), 0u);
    EXPECT_FALSE(nothing.contains(1));
    static constexpr int constants[] = {1, 3, 9};
    static_assert(sorted_view<int>(constants).contains(3) && !sorted_view<int>(constants).contains(4));
}

constexpr int constant()
{
    sorted_set<int> set;
    for (int each : {5, 1, 7, 1})
        set.insert(each);
    sorted_set<int> other;
    other.insert(3);
    set.merge(other);
    set.erase(5);
    int digits = 0;
    for (int each : set)
        digits = digits * 10 + each;
    return digits;
}
static_assert(constant() == 137);

} // namespace
