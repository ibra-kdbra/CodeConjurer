// One test for each mistake that programs of this kind are known to make. Several of them are
// covered in more detail elsewhere; here each stands on its own, with the shortest example.

#include "support.hpp"

#include <clocale>
#include <limits>
#include <sstream>

using json::ErrorCode;
using json::Value;

namespace {

bool refused(std::string_view text) { return !json::try_read(text); }

}  // namespace

// ---- Valid JSON that must not be refused or changed

TEST(KnownDefects, D01_EscapesAreDecoded) {
    EXPECT_EQ(json::read(R"(["say \"hi\""])")[0], "say \"hi\"");
    EXPECT_EQ(json::read(R"(["\u00fc\n"])")[0], "\xC3\xBC\n");
}

TEST(KnownDefects, D02_BracketsInsideStringsInNestedValues) {
    EXPECT_EQ(json::read(R"({"a":{"b":"}"},"c":["]"]})")["a"]["b"], "}");
    EXPECT_EQ(json::read(R"([["[","{"],{"x":"]}"}])")[1]["x"], "]}");
}

TEST(KnownDefects, D03_Exponents) {
    EXPECT_EQ(json::read("[1.5e3]")[0], 1500.0);
    EXPECT_EQ(json::read("[1e+08]")[0], 100000000.0);
    EXPECT_EQ(json::read(json::write(Value(1e300))), 1e300);
}

TEST(KnownDefects, D04_NumbersOfAnySizeGiveAValueOrAReportedError) {
    EXPECT_EQ(json::read("[2147483648]")[0].as<std::int64_t>(), 2147483648);
    EXPECT_EQ(json::try_read("[-]").error().code(), ErrorCode::invalid_number);
    EXPECT_EQ(json::read("[0.0000000000000000000000000000000000000000000001]")[0], 1e-46);
    EXPECT_EQ(json::read("[1" + std::string(100, '0') + ".0]")[0], 1e100);
    EXPECT_EQ(json::try_read("1e999").error().code(), ErrorCode::number_out_of_range);
}

TEST(KnownDefects, D05_AllDigitsAreWritten) {
    EXPECT_EQ(json::write(Value(3.14159265358979)), "3.14159265358979");
    EXPECT_EQ(json::write(Value(100000000.5)), "100000000.5");
}

TEST(KnownDefects, D06_AFloatingPointNumberStaysOne) {
    EXPECT_EQ(json::write(Value(1.0)), "1.0");
    EXPECT_TRUE(json::read(json::write(Value(1.0))).is_floating());
    EXPECT_EQ(json::read("2").as<double>(), 2.0);
}

// ---- Output that would not be JSON

TEST(KnownDefects, D07_StringsAndNamesAreEscaped) {
    EXPECT_EQ(json::write(json::object({{"a\"b", "c\\d\ne"}})), R"({"a\"b":"c\\d\ne"})");
}

TEST(KnownDefects, D08_NotANumberAndInfinityAreErrors) {
    test::expect_code(ErrorCode::not_finite, [] { json::write(Value(std::numeric_limits<double>::quiet_NaN())); });
    test::expect_code(ErrorCode::not_finite, [] { json::write(Value(std::numeric_limits<double>::infinity())); });
}

TEST(KnownDefects, D09_TheNumberBaseOfTheStreamHasNoEffect) {
    std::ostringstream stream;
    stream << std::hex << json::array({255});
    EXPECT_EQ(stream.str(), "[255]");
}

// ---- Text that is no JSON

TEST(KnownDefects, D10_TextBeforeAndAfterTheValue) {
    EXPECT_TRUE(refused("x [1]"));
    EXPECT_TRUE(refused("[1] x"));
    EXPECT_TRUE(refused(R"({"a":1} {"b":2})"));
    EXPECT_EQ(json::read(R"({"a":[1]})"), json::object({{"a", json::array({1})}}));
}

TEST(KnownDefects, D11_CommaBeforeTheEnd) {
    EXPECT_TRUE(refused("[1,2,]"));
    EXPECT_TRUE(refused(R"({"a":1,})"));
    EXPECT_TRUE(refused("[1,"));
}

TEST(KnownDefects, D12_WordsCutShort) {
    for (const char* const text : {"[t]", "[f]", "[n]", "[tru]", "[fals]", "[nul]", "t"}) {
        EXPECT_TRUE(refused(text)) << text;
    }
}

TEST(KnownDefects, D13_LeadingZeros) {
    EXPECT_TRUE(refused("[007]"));
    EXPECT_TRUE(refused("[01]"));
    EXPECT_TRUE(refused("[-01]"));
}

TEST(KnownDefects, D14_ControlCharactersInsideStrings) {
    EXPECT_TRUE(refused("[\"a\nb\"]"));
    EXPECT_TRUE(refused("[\"a\tb\"]"));
    EXPECT_TRUE(refused(test::bytes("[\"a\0b\"]")));
}

TEST(KnownDefects, D15_AnErrorInsideANestedArray) {
    EXPECT_TRUE(refused(R"({"a":[1,x],"b":2})"));
    EXPECT_TRUE(refused("[[1,2,],3]"));
}

// ---- Errors and safety

TEST(KnownDefects, D16_NothingIsPrinted) {
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    static_cast<void>(json::try_read("[1, x"));
    static_cast<void>(json::try_read_file("/this/file/does/not/exist"));
    static_cast<void>(test::error_of([] { json::read_csv("a,b\n1"); }));
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "");
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
}

TEST(KnownDefects, D17_CutOffTextIsReportedLikeOtherErrors) {
    const std::string text = R"({"a":[1.5e+3,"b\u0041",true],"c":{}})";
    for (std::size_t length = 1; length < text.size(); ++length) {
        const json::ReadResult result = json::try_read(text.substr(0, length));
        ASSERT_FALSE(result) << length;
        EXPECT_EQ(result.error().code(), ErrorCode::unexpected_end) << text.substr(0, length);
    }
}

TEST(KnownDefects, D18_ManyNestedBrackets) {
    EXPECT_EQ(json::try_read(std::string(100000, '[')).error().code(), ErrorCode::too_deep);
}

TEST(KnownDefects, D19_BytesAbove127) {
    for (int byte = 128; byte < 256; ++byte) {
        const std::string raw(1, static_cast<char>(byte));
        EXPECT_TRUE(refused(raw));
        EXPECT_TRUE(refused("[" + raw + "]"));
        EXPECT_TRUE(refused("[1" + raw + "]"));
        EXPECT_TRUE(refused("[\"" + raw + "\"]"));
    }
}

TEST(KnownDefects, D20_TheLocaleOfTheProgramIsNotTouched) {
    const std::string before = std::setlocale(LC_ALL, nullptr);
    EXPECT_EQ(json::read("[0.5]")[0], 0.5);
    EXPECT_EQ(std::setlocale(LC_ALL, nullptr), before);
}

// D21, reading time that grows with the square of the size: Growth.ReadingAndWriting.

// ---- C++ interface

TEST(KnownDefects, D22_WhatIsMissingIsAnError) {
    const Value value = json::object({{"a", json::array({1})}});
    test::expect_code(ErrorCode::no_such_member, [&] { static_cast<void>(value["b"]); });
    test::expect_code(ErrorCode::no_such_item, [&] { static_cast<void>(value["a"][1]); });
}

TEST(KnownDefects, D23_NullIsNotZero) {
    Value value = json::object({{"a", nullptr}});
    test::expect_code(ErrorCode::wrong_kind, [&] { static_cast<void>(value["a"].as<int>()); });
    test::expect_code(ErrorCode::no_such_member, [&] { static_cast<void>(value.get<int>("/b")); });
    EXPECT_EQ(value["a"].try_as<bool>(), std::nullopt);
    EXPECT_EQ(value["a"].try_as<std::string>(), std::nullopt);
}

TEST(KnownDefects, D24_AMemberInsideAMissingMember) {
    Value value;
    value["a"]["b"] = 1;
    EXPECT_EQ(json::write(value), R"({"a":{"b":1}})");
}

TEST(KnownDefects, D25_AccessOnTheWrongKindThrowsAStandardException) {
    Value value = 5;
    EXPECT_THROW(value["a"], std::exception);
    EXPECT_THROW(value[0], std::exception);
    EXPECT_EQ(value, 5);
}

TEST(KnownDefects, D26_APartOfTheDocumentAsTheDocument) {
    Value value = json::object({{"part", json::array({"a text that is too long to be stored in place"})}});
    value = value["part"];
    value = value[0];
    EXPECT_EQ(value, "a text that is too long to be stored in place");
}

TEST(KnownDefects, D27_AllIntegerTypesCanBeAssigned) {
    Value value;
    value = 1L;
    value = std::size_t{2};
    value = 3U;
    EXPECT_EQ(value, 3);
    static_assert(!std::is_assignable_v<Value&, int*> && !std::is_assignable_v<Value&, const void*>);
}

TEST(KnownDefects, D28_ACopyMadeWithBraces) {
    const Value value = json::array({1, 2});
    const Value copy{value};
    EXPECT_EQ(copy.size(), 2U);
    const Value of_object{json::object({{"a", 1}})};
    EXPECT_TRUE(of_object.is_object());
}

// D29, the installed package, and D30, the documentation: the tests "package_*" and "readme_*".
