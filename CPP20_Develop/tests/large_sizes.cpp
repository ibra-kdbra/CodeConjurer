// Sizes that need more than 32 bits. The memory is asked for, but only a few bytes of it are ever touched.
#include <kit/array.hpp>
#include <kit/iterate.hpp>
#include <kit/sorted.hpp>
#include <kit/text.hpp>

#include <gtest/gtest.h>

#include <new>

namespace {

constexpr std::size_t large = (std::size_t{1} << 32) + 5;

template <class Action> void unless_memory_is_short(Action&& action)
{
    if constexpr (sizeof(std::size_t) < 8) {
        GTEST_SKIP() << "this machine has no 64 bit addresses";
    } else {
        try {
            action();
        } catch (const std::bad_alloc&) {
            GTEST_SKIP() << "there are no 4 GiB of addresses for this test";
        }
    }
}

TEST(LargeSizes, OfHeapArrays)
{
    unless_memory_is_short([] {
        auto bytes = kit::heap_array<char>::open(large);
        EXPECT_EQ(bytes.size(), large);
        bytes[large - 1] = 'z';
        bytes[large - 2] = 'y';
        const kit::slice<char> end = bytes.all().last(2);
        EXPECT_EQ(end[0], 'y');
        EXPECT_EQ(bytes.all().without_first(large - 1).front(), 'z');
        EXPECT_EQ(bytes.all().middle(large - 2, 2).size(), 2u);
        EXPECT_EQ(kit::text_view(bytes).size(), large);
        EXPECT_EQ(kit::text_view(bytes).last(2), "yz");
    });
}
TEST(LargeSizes, OfGrowingArrays)
{
    unless_memory_is_short([] {
        kit::growing_array<char> bytes;
        bytes.reserve(large + 10);
        bytes.append_open(large);
        bytes.push_back('a');
        bytes.append(kit::text_view("bcd"));
        EXPECT_EQ(bytes.size(), large + 4);
        EXPECT_GE(bytes.capacity(), large + 10);
        bytes.insert(large + 1, 'x');
        bytes.remove(large, 1);
        EXPECT_EQ(kit::text_view(bytes).last(4), "xbcd");
        std::size_t last = 0;
        for (auto [position, value] : kit::enumerate(bytes.all().last(4)))
            last = position;
        EXPECT_EQ(last, 3u);
    });
}
TEST(LargeSizes, OfSortedSets)
{
    unless_memory_is_short([] {
        kit::sorted_set<signed char> numbers;
        numbers.reserve(large);
        EXPECT_GE(numbers.capacity(), large);
        numbers.insert(3);
        numbers.insert(1);
        EXPECT_EQ(numbers.size(), 2u);
    });
}

} // namespace
