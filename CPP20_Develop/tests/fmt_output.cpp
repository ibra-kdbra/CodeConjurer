#include <kit/enums.hpp>
#include <kit/fmt.hpp>
#include <kit/strong.hpp>
#include <kit/text.hpp>

#include <fmt/ranges.h>
#include <gtest/gtest.h>

#include <map>
#include <vector>

KIT_ENUM(Fruit, std::uint8_t, Apple = 1, Pear = 3);
struct Meters : kit::strong<Meters, double, kit::printable> {
    using strong::strong;
};
struct Names : kit::strong<Names, std::map<int, long>, kit::printable> {
    using strong::strong;
};
struct Hidden : kit::strong<Hidden, double> {
    using strong::strong;
};
struct Unknown {};
struct Opaque : kit::strong<Opaque, Unknown, kit::printable> {
    using strong::strong;
};

namespace {

static_assert(!fmt::is_formattable<Hidden>::value, "only with the tag printable");

TEST(Fmt, PrintsSingleValues)
{
    EXPECT_EQ(fmt::format("{} {:.2f} {:>10}|", Meters(2.5), Meters(1), Fruit::Pear), "Meters{2.5} Meters{1.00}   Pear (3)|");
    EXPECT_EQ(fmt::format("{} {}", Fruit{5}, Opaque()), "[unknown] (5) Opaque{not printable}");
    EXPECT_EQ(fmt::format("{:>5}|{:<4}|{}", kit::text_view("abc"), kit::fixed_text("abc"), kit::concat("a", 1)), "  abc|abc |a1");
    EXPECT_EQ(fmt::format("{}", kit::join(", ", 1, 2)), "1, 2");
}
TEST(Fmt, PrintsRanges)
{
    EXPECT_EQ(fmt::format("{}", std::vector{Meters(1), Meters(2.5)}), "[Meters{1}, Meters{2.5}]");
    EXPECT_EQ(fmt::format("{}", std::vector{Fruit::Pear, Fruit::Apple}), "[Pear (3), Apple (1)]");
    EXPECT_EQ(fmt::format("{}", fmt::join(std::vector<kit::text_view>{"a", "b"}, "-")), "a-b");
}

} // namespace
