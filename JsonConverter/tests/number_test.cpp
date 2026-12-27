// Numbers: kinds, limits, rounding, and the text they are written as.

#include "support.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>

using json::ErrorCode;
using test::bits;
using test::expect_refused;

TEST(Numbers, IntegersAreExact) {
    EXPECT_EQ(json::read("[9007199254740993]")[0].as<std::int64_t>(), 9007199254740993);
    EXPECT_EQ(json::read("[18446744073709551615]")[0].as<std::uint64_t>(), 18446744073709551615U);
    const char* const exact[] = {
        "0", "1", "-1", "2147483647", "2147483648", "-2147483648", "-2147483649", "4294967296", "9223372036854775807",
        "9223372036854775808", "-9223372036854775808", "-9223372036854775807", "18446744073709551615",
        "18446744073709551609", "10000000000000000000",
    };
    for (const char* const text : exact) {
        const json::Value value = json::read(text);
        EXPECT_TRUE(value.is_integer()) << text;
        EXPECT_EQ(json::write(value), text);
    }
}

TEST(Numbers, IntegersBeyond64BitsBecomeTheNearestDouble) {
    const char* const huge[] = {
        "18446744073709551616", "18446744073709551620", "-9223372036854775809", "99999999999999999999",
        "123456789012345678901234567890", "-100000000000000000000000",
    };
    json::ReadOptions exact;
    exact.huge_integers = json::HugeIntegers::refuse;
    for (const char* const text : huge) {
        const json::Value value = json::read(text);
        EXPECT_TRUE(value.is_floating()) << text;
        EXPECT_EQ(bits(value.as<double>()), bits(std::strtod(text, nullptr))) << text;
        expect_refused(std::string("[") + text + "]", ErrorCode::number_out_of_range, 1, 2, exact);
    }
    EXPECT_NO_THROW(json::read("[18446744073709551615, -9223372036854775808, 1e300, -0]", exact));
    expect_refused("[" + std::string(400, '9') + "]", ErrorCode::number_out_of_range, 1, 2);
}

TEST(Numbers, FractionOrExponentMakesAFloatingPointNumber) {
    EXPECT_EQ(json::read("[1.5e3]")[0].as<double>(), 1500.0);
    EXPECT_EQ(json::read("[1E2]")[0].as<double>(), 100.0);
    for (const char* const text : {"1.0", "1e0", "1E+2", "1e-2", "0.0", "0e5", "-0.0", "-0"}) {
        EXPECT_TRUE(json::read(text).is_floating()) << text;
    }
    EXPECT_EQ(json::write(json::read("[1.0]")), "[1.0]");
}

TEST(Numbers, ZeroKeepsItsSign) {
    for (const char* const text : {"-0", "-0.0", "-0e10", "-1e-400"}) {
        const double number = json::read(text).as<double>();
        EXPECT_EQ(number, 0.0) << text;
        EXPECT_TRUE(std::signbit(number)) << text;
        EXPECT_EQ(json::write(json::read(text)), "-0.0");
    }
    EXPECT_FALSE(std::signbit(json::read("0.0").as<double>()));
    EXPECT_TRUE(json::read("0").is_integer());
}

TEST(Numbers, TheNearestDoubleLikeTheCompiler) {
    struct Case {
        const char* text;
        double number;
    };
    const Case cases[] = {
        {"0.1", 0.1},
        {"0.30000000000000004", 0.30000000000000004},
        {"1.7976931348623157e308", 1.7976931348623157e308},
        {"1.7976931348623158e308", 1.7976931348623158e308},
        {"5e-324", 5e-324},
        {"2.4703282292062328e-324", 5e-324},
        {"2.2250738585072014e-308", 2.2250738585072014e-308},
        {"2.2250738585072011e-308", 2.2250738585072011e-308},
        {"9007199254740993.0", 9007199254740992.0},
        {"9007199254740993.00000000000000000000001", 9007199254740994.0},
        {"8.5e-1", 0.85},
        {"3.14159265358979", 3.14159265358979},
    };
    for (const Case& test : cases) {
        EXPECT_EQ(bits(json::read(test.text).as<double>()), bits(test.number)) << test.text;
        EXPECT_EQ(bits(json::read(std::string("-") + test.text).as<double>()), bits(-test.number)) << test.text;
    }
}

TEST(Numbers, TooSmallIsZeroAndTooLargeIsAnError) {
    const std::string zeros(400, '0');
    const std::string small[] = {"1e-400", "2e-324", "0." + zeros + "1", "123e-1000", "1e-99999999999999999999999",
                                 "0." + zeros + "1e10", "1" + zeros + "e-900", "0e99999999999999999999", "0.0e400"};
    for (const std::string& text : small) {
        const json::ReadResult result = json::try_read(text);
        ASSERT_TRUE(result) << text << ": " << result.error().what();
        EXPECT_EQ(bits(result.value().as<double>()), bits(0.0)) << text;
    }
    const std::string large[] = {"1e400", "-1e400", "1.8e308", "1.7976931348623159e308", "1" + zeros, "1" + zeros + ".5",
                                 "0." + zeros + "1e900", "1e99999999999999999999999", "123456789e301"};
    for (const std::string& text : large) {
        expect_refused("[" + text + "]", ErrorCode::number_out_of_range, 1, 2);
    }
    // Far apart exponents and zeros that cancel each other out.
    EXPECT_EQ(json::read("0." + zeros + "1e401").as<double>(), 1.0);
    EXPECT_EQ(json::read("1" + zeros + "e-400").as<double>(), 1.0);
}

TEST(Numbers, WrittenWithTheFewestDigits) {
    struct Case {
        double number;
        const char* text;
    };
    const Case cases[] = {
        {0.0, "0.0"},
        {-0.0, "-0.0"},
        {1.0, "1.0"},
        {-1.0, "-1.0"},
        {0.1, "0.1"},
        {100000000.0, "100000000.0"},
        {100000000.5, "100000000.5"},
        {3.14159265358979, "3.14159265358979"},
        {0.30000000000000004, "0.30000000000000004"},
        {123456789012345.6, "123456789012345.6"},
        {9007199254740992.0, "9007199254740992.0"},
        {1e15, "1000000000000000.0"},
        {1e16, "1e+16"},
        {1e300, "1e+300"},
        {1.5e300, "1.5e+300"},
        {0.00001, "0.00001"},
        {0.000001, "1e-06"},
        {-1.25e-7, "-1.25e-07"},
        {5e-324, "5e-324"},
        {1.7976931348623157e308, "1.7976931348623157e+308"},
    };
    for (const Case& test : cases) {
        const std::string text = json::write(json::Value(test.number));
        EXPECT_EQ(text, test.text);
        EXPECT_EQ(bits(json::read(text).as<double>()), bits(test.number));
        EXPECT_TRUE(json::read(text).is_floating());
    }
    EXPECT_EQ(json::write(json::Value(0.5F)), "0.5");
}

// Bit for bit the same as strtod, which rounds correctly, in both directions.
TEST(Numbers, ManyRandomDoubles) {
    test::Generator generator(20240607);
    for (int count = 0; count < 100000; ++count) {
        const double number = generator.finite_double();
        const std::string text = json::write(json::Value(number));
        ASSERT_EQ(bits(std::strtod(text.c_str(), nullptr)), bits(number)) << text;
        ASSERT_EQ(bits(json::read(text).as<double>()), bits(number)) << text;
    }
}

TEST(Numbers, ManyRandomDecimalTexts) {
    test::Generator generator(7);
    const auto digits = [&generator](std::uint64_t count) {
        std::string text;
        for (; count > 0; --count) {
            text += static_cast<char>('0' + generator.below(10));
        }
        return text;
    };
    for (int count = 0; count < 100000; ++count) {
        std::string text = generator.below(2) == 0 ? "-" : "";
        text += static_cast<char>('1' + generator.below(9));
        text += digits(generator.below(25)) + "." + digits(1 + generator.below(25));
        if (generator.below(2) == 0) {
            text += "e" + std::to_string(static_cast<int>(generator.below(680)) - 350);
        }
        const double expected = std::strtod(text.c_str(), nullptr);
        const json::ReadResult result = json::try_read(text);
        if (std::isinf(expected)) {
            ASSERT_FALSE(result) << text;
            ASSERT_EQ(result.error().code(), ErrorCode::number_out_of_range) << text;
        } else {
            ASSERT_TRUE(result) << text;
            ASSERT_EQ(bits(result.value().as<double>()), bits(expected)) << text;
        }
    }
}
