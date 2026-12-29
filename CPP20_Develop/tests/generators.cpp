#include "support.hpp"

#include <kit/generator.hpp>
#include <kit/iterate.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <ranges>
#include <string>
#include <vector>

using kit::elements_of;
using kit::generator;

namespace {

struct local {
    static inline int living = 0;
    local() { ++living; }
    local(const local&) { ++living; }
    ~local() { --living; }
};

generator<int> count(int last)
{
    const local variable;
    for (int i = 1; i <= last; ++i)
        co_yield i;
}

static_assert(std::ranges::input_range<generator<int>> && std::ranges::input_range<generator<const std::string&>>);
static_assert(std::is_nothrow_move_constructible_v<generator<int>> && !std::is_copy_constructible_v<generator<int>>);

TEST(Generator, WorksInALoop)
{
    std::vector<int> seen;
    for (int each : count(3))
        seen.push_back(each);
    EXPECT_EQ(seen, (std::vector{1, 2, 3}));
    for ([[maybe_unused]] int each : count(0))
        FAIL();
    EXPECT_EQ(local::living, 0);
}

TEST(Generator, WorksByHand)
{
    auto numbers = count(2);
    EXPECT_EQ(local::living, 0) << "the body starts at the first advance";
    EXPECT_FALSE(numbers.has_value());
    EXPECT_TRUE(numbers.advance());
    EXPECT_EQ(local::living, 1);
    EXPECT_EQ(numbers.value(), 1);
    EXPECT_EQ(numbers.value(), 1);
    EXPECT_TRUE(numbers.advance());
    EXPECT_EQ(numbers.value(), 2);
    EXPECT_FALSE(numbers.advance());
    EXPECT_FALSE(numbers.has_value());
    EXPECT_EQ(local::living, 0);
    for (int i = 0; i < 3; ++i)
        EXPECT_FALSE(numbers.advance()) << "advancing a finished generator does nothing";
}

TEST(Generator, EndsAtEachPlace)
{
    for (int stop = 0; stop <= 4; ++stop) {
        auto numbers = count(3);
        for (int i = 0; i < stop; ++i)
            numbers.advance();
        EXPECT_EQ(local::living, stop == 0 || stop == 4 ? 0 : 1);
        auto moved = std::move(numbers);
        EXPECT_FALSE(numbers.has_value());
        EXPECT_FALSE(numbers.advance()) << "a generator that was moved from is finished";
        EXPECT_EQ(moved.has_value(), stop >= 1 && stop <= 3);
        numbers = count(1);
        EXPECT_TRUE(numbers.advance());
        numbers = std::move(moved);
        EXPECT_EQ(moved.has_value(), false);
    }
    EXPECT_EQ(local::living, 0);
    generator<int> none;
    EXPECT_FALSE(none.advance());
    EXPECT_TRUE(none.begin() == none.end());
}

TEST(Generator, ContinuesWithTheCurrentValue)
{
    auto numbers = count(4);
    numbers.advance();
    numbers.advance();
    std::vector<int> seen;
    for (int each : numbers)
        seen.push_back(each);
    EXPECT_EQ(seen, (std::vector{2, 3, 4}));
}

generator<int> fails_after(int number)
{
    const local variable;
    for (int i = 1; i <= number; ++i)
        co_yield i;
    throw planned_failure();
}
TEST(Generator, PassesExceptionsOn)
{
    auto numbers = fails_after(1);
    EXPECT_TRUE(numbers.advance());
    EXPECT_THROW(numbers.advance(), planned_failure);
    EXPECT_FALSE(numbers.has_value());
    EXPECT_FALSE(numbers.advance());
    int seen = 0;
    EXPECT_THROW(
        {
            for (int each : fails_after(2))
                seen += each;
        },
        planned_failure);
    EXPECT_EQ(seen, 3);
    EXPECT_THROW(fails_after(0).begin(), planned_failure);
    EXPECT_EQ(local::living, 0);
}

generator<std::string&> references(std::vector<std::string>& texts)
{
    for (std::string& each : texts)
        co_yield each;
}
struct not_copyable {
    int value;
    explicit not_copyable(int number) : value(number) {}
    not_copyable(const not_copyable&) = delete;
};
generator<const not_copyable&> temporary_objects()
{
    co_yield not_copyable(1);
    const not_copyable named(2);
    co_yield named;
}
generator<std::unique_ptr<int>> pointers()
{
    co_yield std::make_unique<int>(1);
    auto named = std::make_unique<int>(2);
    co_yield std::move(named);
    EXPECT_EQ(named, nullptr) << "the caller took it";
}
generator<std::string> values()
{
    const std::string constant = "constant";
    std::string named = "named";
    co_yield named;
    EXPECT_EQ(named, "named") << "named objects are copied";
    co_yield constant;
    co_yield "temporary";
}
TEST(Generator, YieldsReferencesAndTemporaryObjects)
{
    std::vector<std::string> texts{"a", "b"};
    for (std::string& each : references(texts))
        each += "!";
    EXPECT_EQ(texts, (std::vector<std::string>{"a!", "b!"}));
    int sum = 0;
    for (const not_copyable& each : temporary_objects())
        sum = sum * 10 + each.value;
    EXPECT_EQ(sum, 12);
    for (std::unique_ptr<int> each : pointers())
        sum += *each;
    EXPECT_EQ(sum, 15);
    std::string all;
    for (std::string each : values())
        all += each + ' ';
    EXPECT_EQ(all, "named constant temporary ");
}

generator<int> steps_down(int depth)
{
    const local variable;
    co_yield depth;
    if (depth > 0)
        co_yield elements_of(steps_down(depth - 1));
    co_yield -depth;
}
generator<int> catches()
{
    int caught = 0;
    try {
        co_yield elements_of(fails_after(2));
    } catch (const planned_failure&) {
        caught = 100;
    }
    co_yield caught;
    co_yield elements_of(count(0));
    co_yield elements_of(generator<int>());
    auto started = count(3);
    started.advance();
    co_yield elements_of(std::move(started));
    co_yield elements_of(fails_after(0));
}
TEST(Generator, YieldsAllOfAnother)
{
    std::vector<int> seen;
    for (int each : steps_down(3))
        seen.push_back(each);
    EXPECT_EQ(seen, (std::vector{3, 2, 1, 0, 0, -1, -2, -3}));
    seen.clear();
    EXPECT_THROW(
        {
            for (int each : catches())
                seen.push_back(each);
        },
        planned_failure);
    EXPECT_EQ(seen, (std::vector{1, 2, 100, 1, 2, 3}));
    EXPECT_EQ(local::living, 0);
}

generator<int> passes_on(generator<int> source) { co_yield elements_of(std::move(source)); }
generator<int> passes_on_count(int number) { co_yield elements_of(count(number)); }
TEST(Generator, CanBeNestedAfterItHasNestedAnother)
{
    // The one that is taken over was stopped inside of a chain of its own, at each possible place.
    for (int before = 0; before <= 4; ++before) {
        auto started = passes_on(passes_on_count(3));
        for (int i = 0; i < before; ++i)
            started.advance();
        std::vector<int> seen;
        for (int each : passes_on(passes_on(std::move(started))))
            seen.push_back(each);
        std::vector<int> expected;
        for (int i = std::max(before, 1); i <= 3; ++i)
            expected.push_back(i);
        EXPECT_EQ(seen, expected) << before;
    }
    EXPECT_EQ(local::living, 0);
}

TEST(Generator, CanBeNestedDeeply)
{
    // With a cost that grows with the depth, or with recursion, this would take very long or end the program.
    constexpr int depth = 50000;
    {
        auto numbers = steps_down(depth);
        long long values = 0;
        while (numbers.advance())
            ++values;
        EXPECT_EQ(values, 2 * depth + 2);
        auto unfinished = steps_down(depth);
        for (int i = 0; i < depth; ++i)
            unfinished.advance();
        EXPECT_EQ(local::living, depth);
    }
    EXPECT_EQ(local::living, 0);
}

generator<int> many_empty_ones(int number)
{
    for (int i = 0; i < number; ++i)
        co_yield elements_of(count(0));
    co_yield 1;
}
TEST(Generator, TakesManyEmptyOnes)
{
    auto numbers = many_empty_ones(300000);
    EXPECT_TRUE(numbers.advance());
    EXPECT_FALSE(numbers.advance());
}

TEST(Generator, WorksWithRangesAndOtherParts)
{
    int sum = 0;
    for (int each : count(100) | std::views::filter([](int i) { return i % 7 == 0; }) | std::views::take(3))
        sum += each;
    EXPECT_EQ(sum, 7 + 14 + 21);
    std::string text;
    for (auto [number, letter] : kit::zip(count(10), std::string("ab")))
        text += letter + std::to_string(number);
    for (auto [position, number] : kit::enumerate(count(2)))
        text += std::to_string(position) + std::to_string(number);
    EXPECT_EQ(text, "a1b20112");
    EXPECT_EQ(local::living, 0);
}

} // namespace
