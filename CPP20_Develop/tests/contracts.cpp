// Wrong uses end the program with a message, if the checks are switched on.
#undef KIT_CHECKED
#define KIT_CHECKED 1
#include <kit/array.hpp>
#include <kit/bits.hpp>
#include <kit/generator.hpp>
#include <kit/optional.hpp>
#include <kit/signal.hpp>
#include <kit/sorted.hpp>
#include <kit/text.hpp>

#include <gtest/gtest.h>

using kit::slice;

namespace {

#define EXPECT_VIOLATION(statement, text) EXPECT_DEATH(static_cast<void>(statement), "contract violated: " text)

TEST(ContractDeathTest, OfSlices)
{
    const int numbers[] = {1, 2, 3};
    const slice<const int> all(numbers);
    EXPECT_VIOLATION(all[3], "the position is outside of the slice \\(position < size\\(\\)\\)");
    EXPECT_VIOLATION(all.first(4), "the slice has fewer elements");
    EXPECT_VIOLATION(all.last(4), "the slice has fewer elements");
    EXPECT_VIOLATION(all.without_first(4), "the slice has fewer elements");
    EXPECT_VIOLATION(all.without_last(4), "the slice has fewer elements");
    EXPECT_VIOLATION(all.middle(2, 2), "the slice has fewer elements");
    EXPECT_VIOLATION(all.middle(2, static_cast<std::size_t>(-1)), "the slice has fewer elements");
    EXPECT_VIOLATION(slice<int>().front(), "the position is outside of the slice");
    EXPECT_VIOLATION(slice<int>().back(), "the slice is empty");
    EXPECT_EQ(all.middle(3, 0).size(), 0u);
}
TEST(ContractDeathTest, OfArrays)
{
    kit::growing_array<int> numbers(1, 2, 3);
    EXPECT_VIOLATION(numbers[3], "the position is outside of the array");
    EXPECT_VIOLATION((kit::fixed_array<int, 0>()[0]), "the position is outside of the array");
    EXPECT_VIOLATION(numbers.remove(2, 2), "the part to replace is outside of the array");
    EXPECT_VIOLATION(numbers.insert(4, 1), "the part to replace is outside of the array");
    numbers.clear();
    EXPECT_VIOLATION(numbers.pop_back(), "the array is empty");
    EXPECT_VIOLATION(numbers.back(), "the array is empty");
}
TEST(ContractDeathTest, OfOptionals)
{
    EXPECT_VIOLATION(*kit::optional<int>(), "this optional has no value");
    EXPECT_VIOLATION(*kit::optional<int&>(), "this optional has no value");
    EXPECT_VIOLATION(*kit::compact_optional<double>(), "this optional has no value");
    EXPECT_VIOLATION(kit::optional<std::string>()->size(), "this optional has no value");
}
TEST(ContractDeathTest, OfText)
{
    const std::string text = "abc";
    EXPECT_VIOLATION(kit::text_view(text)[3], "the position is outside of the text");
    EXPECT_VIOLATION(kit::text_view(text).first(2).c_str(), "it is not known that a zero byte follows this text");
    EXPECT_VIOLATION(kit::text_view(text).last(4), "the text has fewer characters");
    EXPECT_VIOLATION(kit::text_view::from_c_string(nullptr), "from_c_string needs an address");
    EXPECT_VIOLATION(kit::number(1, 1), "the base of a number must be 2 to 36");
    EXPECT_VIOLATION(kit::number(1, 37), "the base of a number must be 2 to 36");
}
TEST(ContractDeathTest, OfSortedValues)
{
    const int unsorted[] = {1, 3, 2};
    const int repeated[] = {1, 2, 2};
    EXPECT_VIOLATION(kit::sorted_view<int>(unsorted), "the values of a sorted_view must be sorted and different");
    EXPECT_VIOLATION(kit::sorted_view<int>(repeated), "the values of a sorted_view must be sorted and different");
    EXPECT_VIOLATION(kit::sorted_set(1, 2).erase_at(2), "the position is outside of the set");
}
kit::generator<int> one_number() { co_yield 1; }
TEST(ContractDeathTest, OfOtherParts)
{
    EXPECT_VIOLATION(one_number().value(), "this generator has no value now");
    EXPECT_VIOLATION(kit::bit_set<10>().test(10), "the position is outside of the bit set");
    EXPECT_EQ(kit::bit_set<10>().next(11), 10u) << "behind the last bit there is no other one";
    kit::signal<> event;
    EXPECT_VIOLATION(event.subscribe(static_cast<void (*)()>(nullptr)), "a receiver needs a function");
}

} // namespace
