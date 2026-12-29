#include "support.hpp"

#include <kit/array.hpp>
#include <kit/iterate.hpp>

#include <gtest/gtest.h>

#include <any>
#include <array>
#include <initializer_list>
#include <list>
#include <map>
#include <random>
#include <span>
#include <string>
#include <vector>

using kit::fixed_array;
using kit::growing_array;
using kit::heap_array;
using kit::moving;
using kit::moving_slice;
using kit::slice;

namespace {

template <class T> std::vector<T> to_vector(slice<const T> elements) { return std::vector<T>(elements.begin(), elements.end()); }

// ---- slices ----

TEST(Slice, IsMadeFromEverythingThatLiesInOneBlock)
{
    int raw[] = {1, 2, 3};
    std::array<int, 3> standard{1, 2, 3};
    std::vector<int> vector{1, 2, 3};
    const std::vector<int> constant{1, 2, 3};
    growing_array<int> own(1, 2, 3);
    heap_array<int> heap(1, 2, 3);
    fixed_array<int, 3> fixed(1, 2, 3);
    int one = 1;
    const slice<const int> expected(raw);
    EXPECT_TRUE(slice<int>(raw, 3) == expected);
    EXPECT_TRUE(slice<int>(standard) == expected);
    EXPECT_TRUE(slice<int>(vector) == expected);
    EXPECT_TRUE(slice<const int>(constant) == expected);
    EXPECT_TRUE(slice<const int>(own) == expected);
    EXPECT_TRUE(slice<int>(heap) == expected);
    EXPECT_TRUE(slice<int>(fixed) == expected);
    EXPECT_TRUE(slice<const int>(std::span<const int>(raw)) == expected);
    EXPECT_TRUE(kit::slice_of_one(one) == expected.first(1));
    const std::span<const int> back = expected;
    EXPECT_EQ(back.data(), raw);
    EXPECT_EQ(back.size(), 3u);
}

TEST(Slice, NeverLosesConst)
{
    static_assert(std::is_convertible_v<slice<int>, slice<const int>>);
    static_assert(!std::is_constructible_v<slice<int>, slice<const int>>);
    static_assert(!std::is_constructible_v<slice<int>, const std::vector<int>&>);
    static_assert(!std::is_constructible_v<slice<int>, const growing_array<int>&>);
    static_assert(!std::is_constructible_v<slice<int>, std::span<const int>>);
    static_assert(!std::is_constructible_v<slice<int>, std::vector<int>>, "a temporary container cannot be changed through a slice");
    static_assert(!std::is_convertible_v<slice<int>, moving_slice<int>>, "moving has to be asked for");
    static_assert(!std::is_constructible_v<moving_slice<int>, slice<const int>>);
    static_assert(!std::is_constructible_v<slice<long>, slice<int>>);
    static_assert(std::is_same_v<decltype(kit::slice(std::declval<const growing_array<int>&>())), slice<const int>>);
    static_assert(std::is_same_v<decltype(kit::slice(std::declval<growing_array<int>&>())), slice<int>>);
    static_assert(sizeof(slice<int>) == 2 * sizeof(void*) && std::is_trivially_copyable_v<slice<int>>);
    static_assert(std::ranges::contiguous_range<slice<int>> && std::ranges::view<slice<int>> && std::ranges::borrowed_range<slice<int>>);
}

TEST(Slice, GivesParts)
{
    const int raw[] = {1, 2, 3, 4, 5};
    const slice<const int> all(raw);
    EXPECT_EQ(to_vector(all.first(2)), (std::vector{1, 2}));
    EXPECT_EQ(to_vector(all.without_first(2)), (std::vector{3, 4, 5}));
    EXPECT_EQ(to_vector(all.last(2)), (std::vector{4, 5}));
    EXPECT_EQ(to_vector(all.without_last(2)), (std::vector{1, 2, 3}));
    EXPECT_EQ(to_vector(all.middle(1, 3)), (std::vector{2, 3, 4}));
    EXPECT_TRUE(all.middle(5, 0).empty());
    EXPECT_EQ(to_vector(all.first_at_most(9)), to_vector(all));
    EXPECT_EQ(to_vector(all.last_at_most(9)), to_vector(all));
    EXPECT_TRUE(all.without_first_at_most(9).empty());
    EXPECT_TRUE(all.without_last_at_most(9).empty());
    EXPECT_EQ(to_vector(all.middle_at_most(3, 9)), (std::vector{4, 5}));
    EXPECT_TRUE(all.middle_at_most(9, 9).empty());
    EXPECT_EQ(to_vector(all.middle_at_most(1, static_cast<std::size_t>(-1))), (std::vector{2, 3, 4, 5}));
    EXPECT_EQ(all.front(), 1);
    EXPECT_EQ(all.back(), 5);
    EXPECT_EQ(all.at(4), 5);
    EXPECT_THROW(static_cast<void>(all.at(5)), std::out_of_range);
}

TEST(Slice, ComparesContent)
{
    int a[] = {1, 2};
    long b[] = {1, 2, 3};
    EXPECT_TRUE(slice<int>(a) == slice<long>(b).first(2));
    EXPECT_FALSE(slice<int>(a) == slice<long>(b));
    EXPECT_TRUE(slice<int>() == slice<int>(a).first(0));
    a[0] = 5;
    EXPECT_TRUE(slice<int>(a) != slice<long>(b).first(2));
}

TEST(Slice, FindsTheLargestAndTheSmallest)
{
    const int negative[] = {-3, -9, -4};
    EXPECT_EQ(*kit::largest(slice(negative)), -3);
    EXPECT_EQ(*kit::smallest(slice(negative)), -9);
    EXPECT_FALSE(kit::largest(slice<int>()).has_value());
    EXPECT_FALSE(kit::smallest(slice<int>()).has_value());
    std::vector<std::string> texts{"b", "c", "c", "a"};
    EXPECT_EQ(&*kit::largest(texts), &texts[1]);
    *kit::smallest(texts) = "z";
    EXPECT_EQ(texts[3], "z");
}

TEST(Slice, MovesElementsOut)
{
    std::vector<std::string> texts{"first", "second", "third"};
    const moving_slice<std::string> source = moving(texts);
    static_assert(std::is_same_v<decltype(source[0]), std::string&&>);
    static_assert(std::is_same_v<decltype(source.front()), std::string&&>);
    static_assert(std::is_same_v<decltype(source.at(0)), std::string&&>);
    static_assert(std::is_same_v<decltype(*source.begin()), std::string&&>);
    const std::string taken = source[1];
    EXPECT_EQ(taken, "second");
    EXPECT_TRUE(texts[1].empty());
    EXPECT_EQ(source.last(1).size(), 1u);
    growing_array<std::string> rest(source.last(1));
    EXPECT_EQ(rest[0], "third");
    EXPECT_TRUE(texts[2].empty());
    EXPECT_EQ(texts[0], "first");
}

constexpr bool constant_slices()
{
    int raw[] = {4, 1, 3};
    slice<int> all(raw);
    all[1] = 9;
    return *kit::largest(all) == 9 && all.last(1)[0] == 3 && slice<const int>(all) == all;
}
static_assert(constant_slices());

// ---- making arrays ----

TEST(Arrays, DeduceTheirElements)
{
    int x = 1;
    const int y = 2;
    static_assert(std::is_same_v<decltype(growing_array{x, 2}), growing_array<int>>);
    static_assert(std::is_same_v<decltype(heap_array{x, y}), heap_array<int>>);
    static_assert(std::is_same_v<decltype(fixed_array{y, x, 3}), fixed_array<int, 3>>);
    static_assert(std::is_same_v<decltype(growing_array(slice<int>())), growing_array<int>>);
    static_assert(std::is_same_v<decltype(growing_array{slice<const int>()}), growing_array<int>>);
    static_assert(std::is_same_v<decltype(heap_array(slice<const std::string>())), heap_array<std::string>>);
    static_assert(std::is_same_v<decltype(heap_array(moving_slice<std::string>())), heap_array<std::string>>);
    EXPECT_EQ((growing_array{x, 2}).size(), 2u);
    EXPECT_EQ((growing_array{3, 0}).size(), 2u) << "never three elements";
    EXPECT_EQ((growing_array<int>(3)).size(), 1u) << "one value and no count";
}

template <class T> class MakingArrays : public testing::Test {};
using array_types = testing::Types<heap_array<int>, growing_array<int>>;
TYPED_TEST_SUITE(MakingArrays, array_types);

TYPED_TEST(MakingArrays, HaveDefaultElements)
{
    const TypeParam zeros = TypeParam::with_defaults(1000);
    ASSERT_EQ(zeros.size(), 1000u);
    for (int each : zeros)
        EXPECT_EQ(each, 0);
    const auto addresses = heap_array<int*>::with_defaults(50);
    for (int* each : addresses)
        EXPECT_EQ(each, nullptr);
}

TYPED_TEST(MakingArrays, CanBeLeftOpen)
{
    TypeParam open = TypeParam::open(100);
    ASSERT_EQ(open.size(), 100u);
    int next = 0;
    for (int& each : open)
        each = next++;
    EXPECT_EQ(open.back(), 99);
}

TYPED_TEST(MakingArrays, CopyAndMove)
{
    TypeParam first(1, 2, 3);
    TypeParam second(4);
    TypeParam copy = first;
    copy[0] = 9;
    EXPECT_EQ(first[0], 1);
    second = first; // another length
    EXPECT_TRUE(second == first);
    const TypeParam& alias = second;
    second = alias;
    EXPECT_EQ(second.size(), 3u);
    TypeParam moved = std::move(second);
    EXPECT_EQ(moved.size(), 3u);
    EXPECT_TRUE(second.empty());
    second = first;
    EXPECT_TRUE(second == first);
    TypeParam& same = moved;
    moved = std::move(same);
    EXPECT_EQ(moved.size(), 3u) << "moving to itself";
    first = TypeParam();
    EXPECT_TRUE(first.empty());
    swap(first, moved);
    EXPECT_EQ(first.size(), 3u);
    EXPECT_TRUE(first.begin() + 3 == first.end());
}

TYPED_TEST(MakingArrays, RefuseImpossibleSizes)
{
    const volatile std::size_t hidden = static_cast<std::size_t>(-1); // from the compiler, which would warn about these constants
    const std::size_t huge = hidden;
    EXPECT_THROW(static_cast<void>(TypeParam::with_defaults(huge)), std::length_error);
    EXPECT_THROW(static_cast<void>(TypeParam::with_defaults(huge / 4 + 2)), std::length_error) << "4 * this is 4";
    EXPECT_THROW(static_cast<void>(TypeParam::open(huge / 2)), std::length_error);
}

TYPED_TEST(MakingArrays, CheckPositions)
{
    TypeParam all(1, 2);
    EXPECT_EQ(all.at(1), 2);
    EXPECT_THROW(static_cast<void>(all.at(2)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(std::as_const(all).at(2)), std::out_of_range);
    static_assert(std::is_same_v<decltype(std::as_const(all)[0]), const int&>);
    static_assert(std::is_same_v<decltype(std::as_const(all).all()), slice<const int>>);
}

template <class Array> void check_any()
{
    Array changeable(std::any(1), std::any(std::string("x")));
    Array copy = changeable;
    const Array constant = copy;
    Array again = constant;
    Array from_slice(constant.all());
    ASSERT_EQ(again.size(), 2u);
    ASSERT_EQ(from_slice.size(), 2u);
    EXPECT_EQ(std::any_cast<int>(again[0]), 1);
    EXPECT_EQ(std::any_cast<std::string>(from_slice[1]), "x");
}
TEST(Arrays, OfAnyCanBeCopied)
{
    check_any<growing_array<std::any>>();
    check_any<heap_array<std::any>>();
    fixed_array<std::any, 1> one(std::any(5));
    fixed_array<std::any, 1> copy = one;
    const fixed_array<std::any, 1> constant = copy;
    fixed_array<std::any, 1> again(constant);
    EXPECT_EQ(std::any_cast<int>(again[0]), 5);
}

TEST(FixedArray, HasDefaultsAndLengthZero)
{
    const fixed_array<int, 4> zeros;
    for (int each : zeros)
        EXPECT_EQ(each, 0);
    fixed_array<std::string, 0> nothing;
    EXPECT_TRUE(nothing.empty());
    EXPECT_TRUE(nothing.begin() == nothing.end());
    EXPECT_TRUE(nothing.all() == slice<const std::string>());
    EXPECT_THROW(static_cast<void>(nothing.at(0)), std::out_of_range);
    EXPECT_NO_THROW((fixed_array<int, 0>(slice<const int>())));
    EXPECT_THROW((fixed_array<int, 0>(zeros.all())), std::length_error);
    EXPECT_THROW((fixed_array<int, 5>(zeros.all())), std::length_error);
    const fixed_array<int, 2> from_slice(slice<const int>(growing_array{7, 8}));
    EXPECT_EQ(from_slice[1], 8);
    std::vector<std::string> source{"a", "b"};
    fixed_array<std::string, 2> moved(moving(source));
    EXPECT_EQ(moved[1], "b");
    EXPECT_TRUE(source[1].empty());
    fixed_array<no_default, 2> special(no_default(1), no_default(2));
    fixed_array<no_default, 2> copied = special;
    EXPECT_EQ(copied[1].value, 2);
    auto open = fixed_array<int, 3>::open();
    open[2] = 4;
    EXPECT_EQ(open[2], 4);
}

constexpr int constant_arrays()
{
    growing_array<int> all{1, 2, 3, 4, 5};
    const int added[] = {7, 8, 9};
    all.splice(1, 2, slice(added));
    all.append(all.all());
    all.insert(0, all.back());
    fixed_array<int, 3> fixed{1, 2, 3};
    heap_array<int> heap(fixed.all());
    return static_cast<int>(all.size()) * 100 + all[0] * 10 + heap[2];
}
static_assert(constant_arrays() == 1353);

TEST(Arrays, UseParenthesesForElements)
{
    growing_array<std::string> texts;
    texts.emplace_back(std::size_t{3}, 'x');
    EXPECT_EQ(texts[0], "xxx");
    growing_array<std::vector<int>> lists;
    lists.emplace_back(std::size_t{4}, 1);
    EXPECT_EQ(lists[0].size(), 4u);
}

TEST(Arrays, EmptyOnesAllocateNothing)
{
    EXPECT_EQ(growing_array<int>().data(), nullptr);
    EXPECT_EQ(heap_array<int>().data(), nullptr);
    EXPECT_EQ(heap_array<int>::with_defaults(0).data(), nullptr);
    EXPECT_EQ(growing_array<int>(slice<const int>()).capacity(), 0u);
}

// ---- the growing array ----

TEST(GrowingArray, ReplacesParts)
{
    const auto result = [](std::initializer_list<int> added) {
        growing_array<int> all{1, 2, 3, 4, 5};
        all.splice(1, 2, slice<const int>(added.begin(), added.size()));
        return to_vector(std::as_const(all).all());
    };
    EXPECT_EQ(result({7, 8, 9}), (std::vector{1, 7, 8, 9, 4, 5}));
    EXPECT_EQ(result({}), (std::vector{1, 4, 5}));
    EXPECT_EQ(result({7, 8}), (std::vector{1, 7, 8, 4, 5}));
    EXPECT_EQ(result({7}), (std::vector{1, 7, 4, 5}));
}

TEST(GrowingArray, ManagesItsMemory)
{
    growing_array<std::string> all;
    all.reserve(10);
    EXPECT_EQ(all.capacity(), 10u);
    all.reserve(5);
    EXPECT_EQ(all.capacity(), 10u);
    all.push_back("a");
    const std::string* place = all.data();
    for (int i = 0; i < 9; ++i)
        all.push_back("b");
    EXPECT_EQ(all.data(), place);
    all.reserve_more(1);
    EXPECT_GE(all.capacity(), 11u);
    all.pop_back();
    all.shrink_to_fit();
    EXPECT_EQ(all.capacity(), 9u);
    all.clear();
    EXPECT_EQ(all.capacity(), 9u);
    all.shrink_to_fit();
    EXPECT_EQ(all.data(), nullptr);
    EXPECT_THROW(all.reserve(static_cast<std::size_t>(-1) / 8), std::length_error);
    all.push_back("c");
    EXPECT_THROW(all.reserve_more(static_cast<std::size_t>(-1)), std::length_error);
    EXPECT_EQ(all.size(), 1u);
}

TEST(GrowingArray, GrowsInConstantTimeOnAverage)
{
    growing_array<int> all;
    int blocks = 0;
    for (int i = 0; i < 1000000; ++i) {
        const std::size_t before = all.capacity();
        all.push_back(i);
        blocks += all.capacity() != before;
    }
    EXPECT_LT(blocks, 40);
    EXPECT_EQ(all[999999], 999999);
}

TEST(GrowingArray, AddsOpenElements)
{
    growing_array<int> all{1};
    slice<int> added = all.append_open(3);
    ASSERT_EQ(added.size(), 3u);
    for (int& each : added)
        each = 5;
    all.append_defaults(2);
    EXPECT_EQ(to_vector(std::as_const(all).all()), (std::vector{1, 5, 5, 5, 0, 0}));
}

template <class T> class GrowingArrayOf : public testing::Test {};
using element_types = testing::Types<int, std::string, wide_aligned, only_moves, fragile<false>, fragile<true>>;
TYPED_TEST_SUITE(GrowingArrayOf, element_types);

TYPED_TEST(GrowingArrayOf, BehavesLikeVector)
{
    using T = TypeParam;
    std::mt19937 random(20240701);
    const auto below = [&](std::size_t limit) { return static_cast<std::size_t>(random() % limit); };
    {
        growing_array<T> own;
        std::vector<T> standard;
        for (int round = 0; round < 20000; ++round) {
            const int number = static_cast<int>(random() % 1000);
            const std::size_t position = below(standard.size() + 1);
            const std::size_t rest = standard.size() - position;
            const std::ptrdiff_t offset = static_cast<std::ptrdiff_t>(position);
            switch (random() % 9) {
            case 0:
            case 1:
                own.push_back(make<T>(number));
                standard.push_back(make<T>(number));
                break;
            case 2:
                if (!standard.empty()) {
                    own.pop_back();
                    standard.pop_back();
                }
                break;
            case 3:
                own.insert(position, make<T>(number));
                standard.insert(standard.begin() + offset, make<T>(number));
                break;
            case 4: {
                const std::size_t count = below(rest < 5 ? rest + 1 : 5);
                own.remove(position, count);
                standard.erase(standard.begin() + offset, standard.begin() + offset + static_cast<std::ptrdiff_t>(count));
                break;
            }
            case 5: {
                const std::size_t removed = below(rest < 6 ? rest + 1 : 6);
                std::vector<T> added;
                std::vector<T> twin;
                for (std::size_t i = below(7); i > 0; --i) {
                    added.push_back(make<T>(number + static_cast<int>(i)));
                    twin.push_back(make<T>(number + static_cast<int>(i)));
                }
                if constexpr (std::is_copy_constructible_v<T>) {
                    if (random() % 2)
                        own.splice(position, removed, slice<const T>(added));
                    else
                        own.splice(position, removed, moving(added));
                } else {
                    own.splice(position, removed, moving(added));
                }
                standard.erase(standard.begin() + offset, standard.begin() + offset + static_cast<std::ptrdiff_t>(removed));
                standard.insert(standard.begin() + offset, std::make_move_iterator(twin.begin()), std::make_move_iterator(twin.end()));
                break;
            }
            case 6:
                if (random() % 4 == 0)
                    own.shrink_to_fit();
                else
                    own.reserve_more(below(10));
                break;
            case 7:
                own.append_defaults(2);
                standard.resize(standard.size() + 2);
                break;
            default:
                if (standard.size() > 60) {
                    own.clear();
                    standard.clear();
                }
            }
            ASSERT_TRUE(std::as_const(own).all() == slice<const T>(standard)) << "round " << round;
            ASSERT_GE(own.capacity(), own.size());
        }
    }
    EXPECT_EQ(ledger::living, 0);
}

TYPED_TEST(GrowingArrayOf, TakesItsOwnElements)
{
    using T = TypeParam;
    if constexpr (std::is_copy_constructible_v<T>) {
        for (const bool enough_memory : {false, true})
            for (std::size_t position = 0; position <= 5; ++position)
                for (std::size_t removed = 0; removed <= 5 - position; ++removed)
                    for (std::size_t first = 0; first < 5; ++first)
                        for (std::size_t count = 0; count <= 5 - first; ++count) {
                            growing_array<T> own;
                            for (int i = 0; i < 5; ++i)
                                own.push_back(make<T>(i + 1));
                            enough_memory ? own.reserve(20) : own.shrink_to_fit();
                            std::vector<T> standard(own.begin(), own.end());
                            const std::vector<T> added(standard.begin() + static_cast<std::ptrdiff_t>(first),
                                                       standard.begin() + static_cast<std::ptrdiff_t>(first + count));
                            standard.erase(standard.begin() + static_cast<std::ptrdiff_t>(position),
                                           standard.begin() + static_cast<std::ptrdiff_t>(position + removed));
                            standard.insert(standard.begin() + static_cast<std::ptrdiff_t>(position), added.begin(), added.end());
                            own.splice(position, removed, std::as_const(own).all().middle(first, count));
                            ASSERT_TRUE(std::as_const(own).all() == slice<const T>(standard))
                                << position << ' ' << removed << ' ' << first << ' ' << count << ' ' << enough_memory;
                        }
        for (const bool enough_memory : {false, true}) {
            growing_array<T> own;
            own.push_back(make<T>(1));
            own.push_back(make<T>(2));
            enough_memory ? own.reserve(20) : own.shrink_to_fit();
            own.push_back(own[0]);
            own.append(own.all());
            own.insert(1, own[4]);
            enough_memory ? own.reserve(20) : own.shrink_to_fit();
            own.emplace_back(own[1]);
            std::vector<T> expected;
            for (int each : {1, 2, 2, 1, 1, 2, 1, 2})
                expected.push_back(make<T>(each));
            EXPECT_TRUE(std::as_const(own).all() == slice<const T>(expected));
        }
    }
    {
        growing_array<T> own;
        own.push_back(make<T>(7));
        own.shrink_to_fit();
        own.push_back(std::move(own[0]));
        EXPECT_TRUE(own[1] == make<T>(7)) << "moving an own element while the array grows";
    }
    EXPECT_EQ(ledger::living, 0);
}

template <class T> void survive_failures()
{
    // Everything that promises "all or nothing".
    int failures = fail_everywhere([] {
        ledger::steps_left += 6; // the two arrays are made without a failure
        growing_array<T> all(T(1), T(2), T(3));
        const long left = ledger::steps_left;
        ledger::steps_left = -1;
        const growing_array<T> before = all;
        growing_array<T> other(T(8), T(9));
        const auto unchanged = [&](auto&& operation) {
            try {
                operation();
            } catch (const planned_failure&) {
                EXPECT_TRUE(all == before);
                throw;
            }
            ledger::steps_left = -1;
            all = before;
        };
        for (int operation = 0; operation < 8; ++operation) {
            // Each operation gets its own turn: the steps are shared out by the number of the operation.
            if (left % 8 != operation)
                continue;
            ledger::steps_left = left / 8 + 1;
            switch (operation) {
            case 0: unchanged([&] { all.push_back(all[1]); }); break;
            case 1: unchanged([&] { all.append(all.all()); }); break;
            case 2: unchanged([&] { all.reserve(100); }); break;
            case 3: unchanged([&] { all = other; }); break;
            case 4: unchanged([&] { all.append_defaults(3); }); break;
            case 5: unchanged([&] { growing_array<T> copy(all); }); break;
            case 6: unchanged([&] { all.reserve(3), all.shrink_to_fit(); all.emplace_back(5); }); break;
            default: unchanged([&] { heap_array<T> copy(all.all()); heap_array<T> second = copy; copy = second; }); break;
            }
        }
        if (ledger::steps_left < 0 && left > 200)
            return;
        throw planned_failure(); // try more
    });
    EXPECT_GT(failures, 100);
    // Everything else must leave a valid array.
    failures = fail_everywhere([] {
        growing_array<T> all(T(1), T(2), T(3), T(4), T(5));
        const growing_array<T> other(T(8), T(9), T(10));
        all.splice(1, 2, other.all());
        all.splice(1, 3, other.all().first(1));
        all.insert(2, T(3));
        all.remove(0, 2);
        all.reserve(20);
        all.splice(0, 1, other.all());
        all.splice(1, 0, all.all().last(2));
        fixed_array<T, 3> fixed(other.all());
        fixed_array<T, 3> second = fixed;
        second = fixed;
    });
    EXPECT_GT(failures, 20);
}
TEST(GrowingArray, SurvivesFailures)
{
    survive_failures<fragile<false>>();
    survive_failures<fragile<true>>();
    EXPECT_GT(fail_everywhere([] { static_cast<void>(heap_array<fragile<true>>::with_defaults(4)); }), 3);
    EXPECT_GT(fail_everywhere([] { static_cast<void>(growing_array<fragile<true>>::with_defaults(4)); }), 3);
}

TEST(GrowingArray, UsesTheMovesOfItsElements)
{
    struct counting {
        int* made;
        int* assigned;
        counting(int& a, int& b) : made(&a), assigned(&b) {}
        counting(counting&& other) noexcept : made(other.made), assigned(other.assigned) { ++*made; }
        counting& operator=(counting&&) noexcept
        {
            ++*assigned;
            return *this;
        }
    };
    int made = 0;
    int assigned = 0;
    growing_array<counting> all;
    all.reserve(5);
    for (int i = 0; i < 5; ++i)
        all.emplace_back(made, assigned);
    EXPECT_EQ(made, 0);
    all.remove(1);
    EXPECT_EQ(assigned, 3);
    EXPECT_EQ(made, 0);
}

// ---- iterating ----

TEST(Iterate, TwoSequences)
{
    std::vector<int> numbers{1, 2, 3};
    const std::list<std::string> names{"a", "b"};
    std::string seen;
    for (auto [number, name] : kit::zip(numbers, names)) {
        seen += std::to_string(number) + name;
        number *= 10;
    }
    EXPECT_EQ(seen, "1a2b") << "the shorter one decides";
    EXPECT_EQ(numbers, (std::vector{10, 20, 3}));
    seen.clear();
    for (auto [number, letter] : kit::zip(std::vector{4, 5, 6}, std::string("xyz")))
        seen += std::to_string(number) + letter;
    EXPECT_EQ(seen, "4x5y6z") << "temporary containers live as long as the loop";
    for ([[maybe_unused]] auto [a, b] : kit::zip(numbers, std::vector<int>()))
        FAIL();
}

TEST(Iterate, WithNumbers)
{
    growing_array<std::string> texts(std::string("a"), std::string("b"));
    std::size_t expected = 0;
    for (auto [position, text] : kit::enumerate(texts)) {
        EXPECT_EQ(position, expected++);
        text += "!";
    }
    EXPECT_EQ(texts[1], "b!");
    std::map<int, char> map{{5, 'x'}};
    for (auto [position, entry] : kit::enumerate(map))
        EXPECT_EQ(entry.first + static_cast<int>(position), 5);
    for (auto [position, bit] : kit::enumerate(std::vector<bool>{true}))
        EXPECT_TRUE(bit);
}

constexpr int constant_iteration()
{
    const std::array a{1, 2, 3};
    int sum = 0;
    for (auto [x, y] : kit::zip(a, std::array{4, 5}))
        sum += x * y;
    for (auto [position, x] : kit::enumerate(a))
        sum += static_cast<int>(position) * x;
    return sum;
}
static_assert(constant_iteration() == 4 + 10 + 2 + 6);

} // namespace
