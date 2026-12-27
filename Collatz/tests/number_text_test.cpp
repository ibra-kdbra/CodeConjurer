#include "hailstone/number_text.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <string>

using hailstone::Error;
using hailstone::ErrorKind;
using hailstone::Natural;
using hailstone::parse_count;
using hailstone::parse_start;

namespace {

struct Refusal {
    const char* text;
    ErrorKind kind;
    const char* reason;  // must be part of the message
};

void expect_refusal(const Refusal& refusal) {
    SCOPED_TRACE(std::string("input '") + refusal.text + "'");
    try {
        const Natural value = parse_start(refusal.text);
        ADD_FAILURE() << "accepted as " << value.to_decimal();
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), refusal.kind) << error.what();
        EXPECT_NE(std::string(error.what()).find(refusal.reason), std::string::npos) << error.what();
    }
}

}  // namespace

TEST(ParseStart, AcceptsEveryDocumentedForm) {
    const std::pair<const char*, const char*> cases[] = {
        {"27", "27"},
        {"+5", "5"},
        {"007", "7"},
        {"+007", "7"},
        {"  27\t", "27"},
        {"1_000_000", "1000000"},
        {"0x1b", "27"},
        {"0X1B", "27"},
        {"0xffff_ffff", "4294967295"},
        {"+0x10", "16"},
        {"2^10", "1024"},
        {"2^127-1", "170141183460469231731687303715884105727"},
        {"10^50+1", "100000000000000000000000000000000000000000000000001"},
        {"0002^0010+0000", "1024"},
        {"7^0", "1"},
        {"1^99999999999999999999999999", "1"},
        {"0^5+3", "3"},
        {"2^5-31", "1"},
        {"123456789012345678901234567890^2", "15241578753238836750495351562536198787501905199875019052100"},
        {"340282366920938463463374607431768211456", "340282366920938463463374607431768211456"},
    };
    for (const auto& [text, value] : cases) EXPECT_EQ(parse_start(text).to_decimal(), value) << text;
}

TEST(ParseStart, RefusesEverythingElseWithAReason) {
    const Refusal cases[] = {
        {"", ErrorKind::not_a_number, "empty"},
        {"   ", ErrorKind::not_a_number, "empty"},
        {"0", ErrorKind::not_positive, "must be at least 1"},
        {"00", ErrorKind::not_positive, "must be at least 1"},
        {"+0", ErrorKind::not_positive, "must be at least 1"},
        {"0x0", ErrorKind::not_positive, "must be at least 1"},
        {"2^5-32", ErrorKind::not_positive, "must be at least 1"},
        {"0^3", ErrorKind::not_positive, "must be at least 1"},
        {"-5", ErrorKind::not_positive, "must be positive"},
        {"-0", ErrorKind::not_positive, "must be at least 1"},
        {"-0_00", ErrorKind::not_positive, "must be at least 1"},
        {"-0x0", ErrorKind::not_positive, "must be at least 1"},
        {"-0x10", ErrorKind::not_positive, "must be positive"},
        {"-2^5", ErrorKind::not_positive, "must be positive"},
        {"2^5-33", ErrorKind::not_positive, "must be positive"},
        {"-", ErrorKind::not_a_number, "sign"},
        {"+", ErrorKind::not_a_number, "sign"},
        {"+-5", ErrorKind::not_a_number, "not a number"},
        {"-5x", ErrorKind::not_a_number, "unexpected 'x'"},
        {"-5^x", ErrorKind::not_a_number, "'x' should be the exponent"},
        {"-2^3+", ErrorKind::not_a_number, "lacks the number after the power"},
        {"-2^3+100", ErrorKind::not_positive, "begins with a minus sign"},
        {"-abc", ErrorKind::not_a_number, "not a number"},
        {"abc", ErrorKind::not_a_number, "not a number"},
        {"2x", ErrorKind::not_a_number, "unexpected 'x'"},
        {"1.5", ErrorKind::not_a_number, "fraction"},
        {".5", ErrorKind::not_a_number, "fraction"},
        {"1e3", ErrorKind::not_a_number, "exponent notation"},
        {"1E+3", ErrorKind::not_a_number, "exponent notation"},
        {"1e", ErrorKind::not_a_number, "unexpected 'e'"},
        {"1,000", ErrorKind::not_a_number, "comma"},
        {"1 000", ErrorKind::not_a_number, "blank"},
        {"_1", ErrorKind::not_a_number, "'_'"},
        {"1_", ErrorKind::not_a_number, "'_'"},
        {"1__0", ErrorKind::not_a_number, "'_'"},
        {"0x", ErrorKind::not_a_number, "no digits"},
        {"0xg", ErrorKind::not_a_number, "unexpected 'g'"},
        {"0x_1", ErrorKind::not_a_number, "hexadecimal"},
        {"1b", ErrorKind::not_a_number, "unexpected 'b'"},
        {"^5", ErrorKind::not_a_number, "not a number"},
        {"2^", ErrorKind::not_a_number, "lacks the exponent"},
        {"2^-5", ErrorKind::not_a_number, "sign before the exponent"},
        {"2^5+", ErrorKind::not_a_number, "lacks the number after the power"},
        {"2^5+1+1", ErrorKind::not_a_number, "plain decimal"},
        {"2^3^4", ErrorKind::not_a_number, "the exponent in plain decimal"},
        {"0x2^5", ErrorKind::not_a_number, "hexadecimal"},
        {"2^0x5", ErrorKind::not_a_number, "plain decimal"},
        {"2 ^ 5", ErrorKind::not_a_number, "plain decimal"},
        {"0^0", ErrorKind::not_a_number, "0^0"},
        {"\xd9\xa3", ErrorKind::not_a_number, "digits 0 to 9"},          // Arabic digit three
        {"\xef\xbc\x95", ErrorKind::not_a_number, "digits 0 to 9"},      // full-width digit five
        {"\xff\xfe", ErrorKind::not_a_number, "\\xff\\xfe"},             // not valid UTF-8
        {"nan", ErrorKind::not_a_number, "not a number"},
        {"9^999999999", ErrorKind::too_long, "more than 100000"},
        {"2^99999999999999999999999999", ErrorKind::too_long, "more than 100000"},
        {"99999999999999999999^18446744073709551615", ErrorKind::too_long, "more than 100000"},
        {"10^100000", ErrorKind::too_long, "more than 100000"},
    };
    for (const Refusal& refusal : cases) expect_refusal(refusal);
}

TEST(ParseStart, MessagesNameTheWord) {
    try {
        parse_start("12monkeys");
        FAIL();
    } catch (const Error& error) {
        EXPECT_NE(std::string(error.what()).find("'12monkeys'"), std::string::npos);
    }
    // A long word is shortened, and its length is told.
    try {
        parse_start(std::string(500, '7') + "x");
        FAIL();
    } catch (const Error& error) {
        const std::string text = error.what();
        EXPECT_LT(text.size(), 200U);
        EXPECT_NE(text.find("501 characters"), std::string::npos) << text;
    }
}

TEST(ParseStart, DigitLimitIsExact) {
    EXPECT_EQ(parse_start("9999", 4), 9999);
    EXPECT_THROW(parse_start("10000", 4), Error);
    EXPECT_EQ(parse_start("00009999", 4), 9999);  // leading zeros do not count
    EXPECT_EQ(parse_start("0x270f", 4), 9999);
    EXPECT_THROW(parse_start("0x2710", 4), Error);
    EXPECT_EQ(parse_start("10^4-1", 4), 9999);  // the power itself has one digit more
    EXPECT_THROW(parse_start("10^4", 4), Error);
    EXPECT_THROW(parse_start("9^4+9999", 4), Error);
    // What only lies on the way to the result does not count.
    EXPECT_EQ(parse_start("100^0", 1), 1);
    EXPECT_EQ(parse_start("10^1-5", 1), 5);
    EXPECT_EQ(parse_start("0^12345+7", 1), 7);
    EXPECT_THROW(parse_start("10^2-9", 1), Error);  // 91
    try {
        parse_start("10^5-99999", 1);  // is 1
        FAIL();
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), ErrorKind::too_long);
        EXPECT_NE(std::string(error.what()).find("subtracts a number with more than 1 decimal digits"), std::string::npos)
            << error.what();
    }
    EXPECT_EQ(parse_start("10^100000-1").decimal_length(), 100000U);
    EXPECT_EQ(parse_start(std::string(100000, '9')).decimal_length(), 100000U);
    EXPECT_THROW(parse_start("1" + std::string(100000, '0')), Error);
    EXPECT_EQ(parse_start("10^100000", 0).decimal_length(), 100001U);  // no limit
    for (const char* text : {"2^99999999999999999", "3^18446744073709551615", "2^99999999999999999999999"}) {
        try {
            parse_start(text, 0);
            ADD_FAILURE() << text;
        } catch (const Error& error) {
            EXPECT_EQ(error.kind(), ErrorKind::too_long) << text;
            EXPECT_NE(std::string(error.what()).find("too large to be computed"), std::string::npos) << error.what();
        }
    }
}

TEST(ParseCount, AcceptsOnlyPlainNumbersInRange) {
    EXPECT_EQ(parse_count("0", 0, 10, "K"), 0U);
    EXPECT_EQ(parse_count("10", 0, 10, "K"), 10U);
    EXPECT_EQ(parse_count("007", 0, 10, "K"), 7U);
    EXPECT_EQ(parse_count("18446744073709551615", 0, UINT64_MAX, "K"), UINT64_MAX);
    for (const char* text : {"", "-1", "+1", "3x", "x", "1.0", " 1", "11", "18446744073709551616", "99999999999999999999999"}) {
        try {
            parse_count(text, 0, 10, "--top");
            ADD_FAILURE() << "accepted '" << text << "'";
        } catch (const Error& error) {
            EXPECT_EQ(std::string(error.what()).find("--top expects a whole number from 0 to 10, got '"), 0U) << error.what();
        }
    }
    EXPECT_THROW(parse_count("18446744073709551616", 0, UINT64_MAX, "K"), Error);
    EXPECT_THROW(parse_count("0", 1, 9, "K"), Error);
}

TEST(Quoted, EscapesWhatATerminalWouldInterpret) {
    EXPECT_EQ(hailstone::quoted("a\x1b[31m\n"), "'a\\x1b[31m\\x0a'");
    EXPECT_EQ(hailstone::quoted("\xd9\xa3"), "'\xd9\xa3'");
    EXPECT_EQ(hailstone::quoted("\xe2\x80\xae"), "'\\xe2\\x80\\xae'");  // right-to-left override
    EXPECT_EQ(hailstone::quoted("\xe2\x82"), "'\\xe2\\x82'");           // cut off
}
