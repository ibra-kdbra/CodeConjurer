#include "nodewise/quantity.hpp"

#include <clocale>
#include <limits>

#include "support.hpp"

namespace nodewise {
namespace {

using test::error_of;

double value(std::string_view text) { return read_number(text).value; }
ErrorKind refusal(std::string_view text) {
    return error_of([&] { read_number(text); }).kind();
}

TEST(ReadNumber, PlainAndScientific) {
    EXPECT_EQ(value("5"), 5);
    EXPECT_EQ(value("-3.3"), -3.3);
    EXPECT_EQ(value("+2"), 2);
    EXPECT_EQ(value(".5"), 0.5);
    EXPECT_EQ(value("5."), 5);
    EXPECT_EQ(value("1e-6"), 1e-6);
    EXPECT_EQ(value("1E+3"), 1000);
    EXPECT_EQ(value("0"), 0);
    EXPECT_EQ(value("0e999"), 0);
    EXPECT_EQ(value("-0.000"), 0);
    EXPECT_EQ(value("1.7976931348623157e308"), std::numeric_limits<double>::max());
    EXPECT_EQ(value("0.00000000000000000000000000000000000000000000000001"), 1e-50);
}

TEST(ReadNumber, EverySuffixInBothCases) {
    const std::pair<const char*, double> suffixes[] = {
        {"1t", 1e12},  {"1g", 1e9},   {"1meg", 1e6},        {"1k", 1e3},          {"1m", 1e-3},   {"1u", 1e-6}, {"1n", 1e-9},
        {"1p", 1e-12}, {"1f", 1e-15}, {"1\xc2\xb5", 1e-6}, {"1\xce\xbc", 1e-6}, {"1T", 1e12},   {"1G", 1e9},  {"1MEG", 1e6},
        {"1Meg", 1e6}, {"1K", 1e3},   {"1U", 1e-6},         {"1N", 1e-9},         {"1P", 1e-12}};
    for (const auto& [text, expected] : suffixes) EXPECT_EQ(value(text), expected) << text;
}

TEST(ReadNumber, IsRoundedOnce) {
    // 4.7 * 1000 and 0.7 * 1e-6 in floating point are not the nearest numbers to the exact products.
    EXPECT_EQ(value("4.35k"), 4350);
    EXPECT_EQ(value("0.7u"), 0.7e-6);
    EXPECT_EQ(value("1e3k"), 1e6);
    EXPECT_EQ(value("1e300n"), 1e291);
    EXPECT_EQ(value("1e-320t"), 1e-308);
}

TEST(ReadNumber, UnitWordsMayFollow) {
    EXPECT_EQ(value("10kohm"), 1e4);
    EXPECT_EQ(value("3Ohms"), 3);
    EXPECT_EQ(value("100nF"), 1e-7);
    EXPECT_EQ(value("50Hz"), 50);
    EXPECT_EQ(value("5MegHz"), 5e6);
    EXPECT_EQ(value("12V"), 12);
    EXPECT_EQ(value("2mA"), 2e-3);
    EXPECT_EQ(value("10mH"), 1e-2);
    EXPECT_EQ(value("3ms"), 3e-3);
    EXPECT_EQ(value("7w"), 7);
    EXPECT_EQ(value("90deg"), 90);
    EXPECT_EQ(value("1h"), 1);
    EXPECT_EQ(value("1ff"), 1e-15);
}

TEST(ReadNumber, RefusesOtherLetters) {
    for (const char* text : {"10kx", "5volt5", "5k5", "1..2", "1.2.3", "--1", "+-1", "e5", "k", "", ".", "-", "1e", "1e+", "1 k",
                             "0x10", "1,5", "5ohmk", "1mm", "1meg2", "1_000", "\xc2\xb5"})
        EXPECT_EQ(refusal(text), ErrorKind::syntax) << text;
}

TEST(ReadNumber, RefusesWhatIsNotANumber) {
    for (const char* text : {"nan", "NaN", "-nan", "nan(1)", "inf", "Inf", "-inf", "infinity", "INFINITY"})
        EXPECT_EQ(refusal(text), ErrorKind::syntax) << text;
}

TEST(ReadNumber, RefusesOverflowAndUnderflow) {
    for (const char* text : {"1e999", "1e309", "-1e309", "1e300t", "1e99999999999999999999", "1e-400", "1e-320p", "-1e-999999999999"})
        EXPECT_EQ(refusal(text), ErrorKind::invalid_value) << text;
    EXPECT_NE(std::string(error_of([] { read_number("1e999"); }).what()).find("too large"), std::string::npos);
    EXPECT_NE(std::string(error_of([] { read_number("1e-999"); }).what()).find("too small"), std::string::npos);
}

TEST(ReadNumber, HundredsOfDigits) {
    const std::string nines(320, '9');
    const Error error = error_of([&] { read_number(nines); });
    EXPECT_EQ(error.kind(), ErrorKind::invalid_value);
    EXPECT_LT(std::string(error.what()).size(), 300U);
    EXPECT_EQ(value(nines + "e-320"), 1);
    EXPECT_EQ(value("0." + std::string(400, '0') + "1e401"), 1);
}

TEST(ReadNumber, MarksTheTraps) {
    EXPECT_TRUE(read_number("5M").capital_mega);
    EXPECT_TRUE(read_number("5Mohm").capital_mega);
    EXPECT_EQ(value("5M"), 5e-3);
    EXPECT_FALSE(read_number("5m").capital_mega);
    EXPECT_FALSE(read_number("5Meg").capital_mega);
    EXPECT_TRUE(read_number("1F").bare_farad);
    EXPECT_EQ(value("1F"), 1e-15);
    EXPECT_FALSE(read_number("1f").bare_farad);
    EXPECT_FALSE(read_number("1uF").bare_farad);
}

TEST(WriteNumber, ComesBackUnchanged) {
    for (const double number : {0.0, 1.0, -1.0, 0.1, 1.0 / 3, 1e-300, 1.7976931348623157e308, 4.9e-324, 123456789012345680.0, 0.133e-6})
        EXPECT_EQ(value(write_number(number)), number) << write_number(number);
    EXPECT_EQ(write_number(-0.0), "0");
}

TEST(FormatPlain, SignificantDigits) {
    EXPECT_EQ(format_plain(2.4, 6), "2.4");
    EXPECT_EQ(format_plain(1.0 / 3, 6), "0.333333");
    EXPECT_EQ(format_plain(1.0 / 3, 3), "0.333");
    EXPECT_EQ(format_plain(1.33e-7, 6), "1.33e-07");
    EXPECT_EQ(format_plain(-1234567, 3), "-1.23e+06");
    EXPECT_EQ(format_plain(0.1, 17), "0.10000000000000001");
    EXPECT_EQ(format_plain(-0.0, 6), "0");
}

TEST(FormatEngineering, ChoosesThePrefix) {
    EXPECT_EQ(format_engineering(0, "V", 6), "0 V");
    EXPECT_EQ(format_engineering(-0.0, "V", 6), "0 V");
    EXPECT_EQ(format_engineering(2.4, "A", 6), "2.4 A");
    EXPECT_EQ(format_engineering(1.33e-7, "A", 6), "133 nA");
    EXPECT_EQ(format_engineering(-1.33e-7, "A", 6), "-133 nA");
    EXPECT_EQ(format_engineering(4700, "ohm", 6), "4.7 kohm");
    EXPECT_EQ(format_engineering(5e6, "ohm", 6), "5 Mohm");
    EXPECT_EQ(format_engineering(60000, "A", 3), "60 kA");
    EXPECT_EQ(format_engineering(1e-15, "F", 3), "1 fF");
    EXPECT_EQ(format_engineering(1e12, "ohm", 3), "1 Tohm");
    EXPECT_EQ(format_engineering(123456, "V", 3), "123 kV");
    EXPECT_EQ(format_engineering(12, "", 3), "12");
    EXPECT_EQ(format_engineering(12000, "", 3), "12 k");
}

TEST(FormatEngineering, RoundingMovesToTheNextPrefix) {
    EXPECT_EQ(format_engineering(0.99999999, "A", 6), "1 A");
    EXPECT_EQ(format_engineering(999.9996, "V", 6), "1 kV");
    EXPECT_EQ(format_engineering(999.999, "V", 6), "999.999 V");
}

TEST(FormatEngineering, OutsideOfThePrefixes) {
    EXPECT_EQ(format_engineering(1e15, "V", 6), "1e+15 V");
    EXPECT_EQ(format_engineering(2.5e-16, "A", 6), "2.5e-16 A");
}

TEST(Numbers, DoNotDependOnTheLocale) {
    // At least one of these has a decimal comma where it is installed; "C" always exists.
    for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "C"}) {
        if (std::setlocale(LC_ALL, name) == nullptr) continue;
        EXPECT_EQ(value("1.5"), 1.5);
        EXPECT_EQ(refusal("1,5"), ErrorKind::syntax);
        EXPECT_EQ(write_number(1.5), "1.5");
        EXPECT_EQ(format_engineering(1500, "V", 6), "1.5 kV");
    }
    std::setlocale(LC_ALL, "C");
}

}  // namespace
}  // namespace nodewise
