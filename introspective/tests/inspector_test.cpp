// How the console of the examples reads values. The commands are tested with inspector_*.txt.
#include <inspector.h>

#include <gtest/gtest.h>

namespace {

template <class Type>
std::string read(std::string const& text)
{
    Type value{};
    return inspector::from_text(text, value) ? inspector::to_text(value) : "refused";
}
enum class Level : signed char { Low = -1, High = 1 };

TEST(Inspector, NumbersFitIntoTheirType)
{
    EXPECT_EQ(read<float>("0.5"), "0.5");
    EXPECT_EQ(read<float>("3.4e38"), "3.4e+38");
    EXPECT_EQ(read<float>("1e39"), "refused");
    EXPECT_EQ(read<float>("-1e300"), "refused");
    EXPECT_EQ(read<float>("inf"), "inf");
    EXPECT_EQ(read<double>("1e300"), "1e+300");
    EXPECT_EQ(read<double>("1e999"), "refused");
    EXPECT_EQ(read<double>("1e-999"), "0");
    for (char const* const text : {"", " 1", "1 ", "1,5", "one", "1e", "0.5.1"})
        EXPECT_EQ(read<double>(text), "refused") << text;
    EXPECT_EQ(read<unsigned char>("255"), "255");
    for (char const* const text : {"", "256", "-1", "1.0", " 1", "0x1", "99999999999999999999999"})
        EXPECT_EQ(read<unsigned char>(text), "refused") << text;
    EXPECT_EQ(read<Level>("-1"), "-1");
    EXPECT_EQ(read<Level>("128"), "refused");
    EXPECT_EQ(read<std::optional<int>>("nil"), "nil");
    EXPECT_EQ(read<std::optional<int>>("7"), "7");
    EXPECT_EQ(read<bool>("true"), "true");
    EXPECT_EQ(read<bool>("1"), "refused");
}

}  // namespace
