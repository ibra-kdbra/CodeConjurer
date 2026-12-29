// Numbers, functions, marks and tables.
#include <clocale>
#include <limits>

#include "helpers.hpp"
#include "trig/files.hpp"
#include "trig/lettering.hpp"
#include "trig/marks.hpp"
#include "trig/table.hpp"
#include "trig/text.hpp"

using namespace trig;

TEST(numbers, decimal) {
    CHECK_EQUAL(*parseDecimal("-1.5"), -1.5);
    CHECK_EQUAL(*parseDecimal("1e3"), 1000.0);
    CHECK_EQUAL(*parseDecimal("+.5"), 0.5);
    CHECK_EQUAL(*parseDecimal("5."), 5.0);
    for (const char* text : {"", " ", ".", "-", "1 ", " 1", "1,5", "nan", "inf", "-inf", "infinity", "0x", "0x10", "1e", "1e+", "1e999", "-1e999", "1.2.3", "--1", "1e5.5"})
        CHECK(!parseDecimal(text));
    CHECK(!parseDecimal(std::string(10000, '1')));
    CHECK(!parseDecimal(std::string("0.") + std::string(10000, '0')));
    CHECK(!parseDecimal(std::string("1\0", 2)));
}

TEST(numbers, amounts) {
    const auto is = [](const char* text, double factor) {
        const auto amount = parseAmount(text, true);
        CHECK(amount && amount->ofPi && near(amount->value, factor, 1e-15));
    };
    is("pi", 1);
    is("-pi", -1);
    is("+pi", 1);
    is("2pi", 2);
    is("-2pi", -2);
    is("0.5pi", 0.5);
    is("pi/2", 0.5);
    is("3pi/4", 0.75);
    is("-3pi/4", -0.75);
    is("pi/0.5", 2);
    CHECK(!parseAmount("1.5", true)->ofPi);
    CHECK_EQUAL(parseAmount("1.5", true)->value, 1.5);
    for (const char* text : {"", "pi pi", "pipi", "1/0", "pi/0", "pi/", "/pi", "pi/-2", "1/2", "2 pi", "pi2", "pi*2", "nan", "inf", "0x", "infpi", "nanpi", "pi/inf", "p", "1e308pi", "--pi"})
        CHECK(!parseAmount(text, true));
    CHECK(!parseAmount(std::string(10000, '9') + "pi", true));
    CHECK(!parseAmount("pi", false));
    CHECK(!parseAmount("2pi", false));
    CHECK_EQUAL(parseAmount("90", false)->value, 90.0);
}

TEST(numbers, as_text) {
    CHECK_EQUAL(formatNumber(0.5), "0.5");
    CHECK_EQUAL(formatNumber(-0.0), "0");
    CHECK_EQUAL(formatNumber(pi / 2), "1.57079632679");
    CHECK_EQUAL(formatNumber(1e20), "1e+20");
    CHECK_EQUAL(formatFixed(-0.001, 2), "0.00");
    CHECK_EQUAL(formatFixed(-0.5, 1), "-0.5");
    CHECK_EQUAL(formatFixed(12.345, 0), "12");
    CHECK_EQUAL(withMinusSign("-1 - 2"), "\xe2\x88\x92" "1 \xe2\x88\x92 2");
}

TEST(numbers, language_does_not_matter) {
    // Not every system has such a language; the shell test tries it with the whole program, too.
    for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "de_DE"})
        if (std::setlocale(LC_ALL, name)) break;
    CHECK_EQUAL(formatNumber(1.5), "1.5");
    CHECK_EQUAL(formatFixed(1.5, 2), "1.50");
    CHECK_EQUAL(*parseDecimal("1.5"), 1.5);
    std::setlocale(LC_ALL, "C");
}

namespace {

double at(Function f, double x, Unit unit = Unit::Radians) { return evaluate(f, {x, false}, unit).value_or(NAN); }
double ofPi(Function f, double factor) { return evaluate(f, {factor, true}, Unit::Radians).value_or(NAN); }

}  // namespace

TEST(functions, reference_values) {
    // sin, cos, tan, asin, acos, atan; NAN stands for "not defined".
    const struct {
        double x;
        double values[6];
    } rows[] = {
        {0, {0, 1, 0, 0, 1.57079632679, 0}},
        {0.5, {0.479425538604, 0.87758256189, 0.546302489844, 0.523598775598, 1.0471975512, 0.463647609001}},
        {1, {0.841470984808, 0.540302305868, 1.55740772465, 1.57079632679, 0, 0.785398163397}},
        {-1, {-0.841470984808, 0.540302305868, -1.55740772465, -1.57079632679, 3.14159265359, -0.785398163397}},
        {2, {0.909297426826, -0.416146836547, -2.18503986326, NAN, NAN, 1.10714871779}},
        {-4, {0.756802495308, -0.653643620864, -1.15782128235, NAN, NAN, -1.32581766367}},
    };
    for (const auto& row : rows)
        for (Function f : allFunctions) {
            const double expected = row.values[index(f)];
            const double value = at(f, row.x);
            CHECK(std::isnan(expected) ? std::isnan(value) : near(value, expected, 6e-12));
        }
}

TEST(functions, limits_of_definition) {
    CHECK(evaluate(Function::Asin, {1, false}, Unit::Radians).has_value());
    CHECK(evaluate(Function::Acos, {-1, false}, Unit::Degrees).has_value());
    CHECK(!evaluate(Function::Asin, {1.0000001, false}, Unit::Radians));
    CHECK(!evaluate(Function::Acos, {-1.0000001, false}, Unit::Degrees));
    for (Function f : allFunctions) {
        CHECK(!evaluate(f, {std::numeric_limits<double>::infinity(), false}, Unit::Radians));
        CHECK(!evaluate(f, {NAN, false}, Unit::Degrees));
    }
}

TEST(functions, degrees_are_exact) {
    using F = Function;
    const auto degrees = [](F f, double x) { return at(f, x, Unit::Degrees); };
    CHECK_EQUAL(degrees(F::Sin, 90), 1.0);
    CHECK_EQUAL(degrees(F::Sin, 180), 0.0);
    CHECK_EQUAL(degrees(F::Sin, 30), 0.5);
    CHECK_EQUAL(degrees(F::Sin, -30), -0.5);
    CHECK_EQUAL(degrees(F::Sin, 36000000180.0), 0.0);
    CHECK_EQUAL(degrees(F::Cos, 180), -1.0);
    CHECK_EQUAL(degrees(F::Cos, 60), 0.5);
    CHECK_EQUAL(degrees(F::Cos, 270), 0.0);
    CHECK_EQUAL(degrees(F::Tan, 45), 1.0);
    CHECK_EQUAL(degrees(F::Tan, 135), -1.0);
    CHECK_EQUAL(degrees(F::Tan, -720), 0.0);
    for (double pole : {90.0, -90.0, 270.0, 450.0, 36000000090.0}) CHECK(!evaluate(F::Tan, {pole, false}, Unit::Degrees));
    CHECK_EQUAL(degrees(F::Asin, 1), 90.0);
    CHECK_EQUAL(degrees(F::Asin, 0.5), 30.0);
    CHECK_EQUAL(degrees(F::Acos, -1), 180.0);
    CHECK_EQUAL(degrees(F::Acos, 0.5), 60.0);
    CHECK_EQUAL(degrees(F::Atan, 1), 45.0);
    CHECK_EQUAL(degrees(F::Atan, -1), -45.0);
    // All others agree with the calculation in radians.
    for (int d = -720; d <= 720; ++d)
        for (F f : {F::Sin, F::Cos}) CHECK(near(degrees(f, d), at(f, d * pi / 180), 1e-14));
}

TEST(functions, multiples_of_pi_are_exact) {
    using F = Function;
    CHECK_EQUAL(ofPi(F::Sin, 1), 0.0);
    CHECK_EQUAL(ofPi(F::Sin, 1e6), 0.0);
    CHECK_EQUAL(ofPi(F::Sin, 1.0 / 6), 0.5);
    CHECK_EQUAL(ofPi(F::Cos, 0.5), 0.0);
    CHECK_EQUAL(ofPi(F::Cos, 1.0 / 3), 0.5);
    CHECK_EQUAL(ofPi(F::Tan, -0.25), -1.0);
    CHECK(!evaluate(F::Tan, {0.5, true}, Unit::Radians));
    CHECK(!evaluate(F::Tan, {-1.5, true}, Unit::Radians));
    for (int n = -48; n <= 48; ++n) {
        CHECK(near(ofPi(F::Sin, n / 12.0), std::sin(n * pi / 12), 1e-14));
        CHECK(near(ofPi(F::Cos, n / 12.0), std::cos(n * pi / 12), 1e-14));
        CHECK((((n % 12) + 12) % 12 == 6) == !evaluate(F::Tan, {n / 12.0, true}, Unit::Radians).has_value());
    }
    // Numbers near a multiple are not taken for it.
    CHECK(near(ofPi(F::Sin, 1 + 1e-9), -pi * 1e-9, 1e-15));
    // A decimal number is never exactly a pole.
    CHECK(evaluate(F::Tan, {pi / 2, false}, Unit::Radians).has_value());
}

TEST(functions, names_and_keys) {
    std::string keys;
    for (Function f : allFunctions) {
        keys += keyOf(f);
        CHECK(functionNamed(shortName(f)) == f);
    }
    CHECK_EQUAL(keys, "sctioa");
    CHECK(!functionNamed("SIN"));
    CHECK(!functionNamed(""));
}

// ---------------------------------------------------------------- marks

namespace {

/// The large marks of a range that is shown on so many pixels, as one text.
std::string largeMarks(Meaning meaning, double low, double high, double pixels) {
    const auto room = [](const std::string& text) { return textWidth(text, 13) * 1.5 + 8; };
    const Spacing spacing = chooseSpacing(meaning, low, high, pixels / (high - low), 60, room, 7);
    std::string all;
    for (const Mark& mark : marksBetween(spacing, meaning, low, high))
        if (mark.large) all += (all.empty() ? "" : " ") + markText(spacing, meaning, mark.number);
    std::string plain;
    for (std::size_t i = 0; i < all.size();) {
        if (all.compare(i, 3, "\xe2\x88\x92") == 0) {
            plain += '-';
            i += 3;
        } else if (all.compare(i, 2, "\xcf\x80") == 0) {
            plain += "pi";
            i += 2;
        } else {
            plain += all[i++];
        }
    }
    return plain;
}

}  // namespace

TEST(marks, lists) {
    CHECK_EQUAL(largeMarks(Meaning::Number, -4, 4, 800), "-4 -3 -2 -1 0 1 2 3 4");
    CHECK_EQUAL(largeMarks(Meaning::Number, -1, 1, 400), "-1.0 -0.5 0 0.5 1.0");
    CHECK_EQUAL(largeMarks(Meaning::Number, 0, 0.3, 300), "0 0.1 0.2 0.3");
    CHECK_EQUAL(largeMarks(Meaning::Radians, -2 * pi, 2 * pi, 600), "-2pi -3pi/2 -pi -pi/2 0 pi/2 pi 3pi/2 2pi");
    CHECK_EQUAL(largeMarks(Meaning::Radians, -2 * pi, 2 * pi, 300), "-2pi -pi 0 pi 2pi");
    CHECK_EQUAL(largeMarks(Meaning::Radians, 0, pi, 500), "0 pi/6 pi/3 pi/2 2pi/3 5pi/6 pi");
    CHECK_EQUAL(largeMarks(Meaning::Radians, -0.3, 0.3, 500), "-0.3 -0.2 -0.1 0 0.1 0.2 0.3");
    CHECK_EQUAL(largeMarks(Meaning::Degrees, -pi, pi, 300), "-180\xc2\xb0 -90\xc2\xb0 0\xc2\xb0 90\xc2\xb0 180\xc2\xb0");
}

TEST(marks, last_small_mark_is_there) {
    const Spacing tenths{1, 1, false, 5};
    const auto marks = marksBetween(tenths, Meaning::Number, -4, 4);
    CHECK_EQUAL(marks.size(), 41U);
    CHECK_EQUAL(marks.front().value.value, -4.0);
    CHECK_EQUAL(marks.back().value.value, 4.0);
    CHECK_EQUAL(marksBetween({1, 10, false, 5}, Meaning::Number, 0, 0.3).size(), 16U);
    CHECK_EQUAL(marksBetween({1, 6, true, 2}, Meaning::Radians, -2 * pi, 2 * pi).size(), 49U);
}

TEST(marks, distances_for_all_widths) {
    const auto room = [](const std::string& text) { return textWidth(text, 13) * 1.5 + 8; };
    for (Meaning meaning : {Meaning::Number, Meaning::Radians, Meaning::Degrees}) {
        for (double width = 1e-6; width <= 1.0000001e6; width *= 1.7) {
            for (double pixels : {300.0, 1280.0, 16384.0}) {
                for (double middle : {0.0, 0.7, -123456.0, 1e6}) {
                    const double low = middle - width / 2, high = middle + width / 2, scale = pixels / width;
                    const Spacing spacing = chooseSpacing(meaning, low, high, scale, 60, room, 7);
                    const double distance = toPlane(meaning, spacing.size()) * scale;
                    CHECK(distance >= 45);  // 60, or a little less where only one number would be visible
                    CHECK(distance <= 1400);  // 1.5 times the longest text, and the next step is at most 2.8 times as far
                    // One, two or five times a power of ten, or a part of the turn.
                    double digits = spacing.size() * (spacing.ofPi ? 6 / pi : 1);
                    if (!spacing.ofPi && !(meaning == Meaning::Degrees && std::fmod(spacing.up, 15) == 0)) {
                        while (digits < 0.99) digits *= 10;
                        while (digits > 9.9) digits /= 10;
                        CHECK(near(digits, 1, 1e-9) || near(digits, 2, 1e-9) || near(digits, 5, 1e-9));
                    }
                    double last = -1e300;
                    for (const Mark& mark : marksBetween(spacing, meaning, low, high)) {
                        CHECK(mark.place >= low && mark.place <= high);
                        CHECK(mark.place > last);
                        last = mark.place;
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------- tables

namespace {

Steps stepsOf(Amount low, Amount high, Amount step) {
    std::string error;
    const auto steps = Steps::make(low, high, step, error);
    CHECK_EQUAL(error, "");
    return steps.value_or(Steps{});
}

std::string tableOf(const std::vector<Function>& functions, Unit unit, const Steps& steps, TableFormat format) {
    const TemporaryDirectory place;
    const auto path = place.path() / "table";
    std::string error;
    OutputFile file(path);
    writeTable(functions, unit, steps, format, file);
    CHECK(file.commit(error));
    return contentOf(path);
}

}  // namespace

TEST(table, number_of_rows_does_not_depend_on_rounding) {
    CHECK_EQUAL(stepsOf({0}, {1}, {0.1}).count(), 11);
    CHECK_EQUAL(stepsOf({0}, {0.3}, {0.1}).count(), 4);
    CHECK_EQUAL(stepsOf({-4}, {4}, {0.2}).count(), 41);
    CHECK_EQUAL(stepsOf({0}, {1}, {0.3}).count(), 4);
    CHECK_EQUAL(stepsOf({0}, {1}, {2}).count(), 1);
    CHECK_EQUAL(stepsOf({0}, {1}, {1e-6}).count(), 1000001);
    CHECK_EQUAL(stepsOf({-1, true}, {1, true}, {1.0 / 12, true}).count(), 25);
    CHECK_EQUAL(stepsOf({0}, {7}, {1, true}).count(), 3);
    for (int n = 1; n <= 1000; ++n) CHECK_EQUAL(stepsOf({0}, {n / 10.0}, {0.1}).count(), n + 1);
}

TEST(table, numbers_are_exact) {
    const Steps steps = stepsOf({-0.7}, {2}, {0.1});
    CHECK_EQUAL(steps.at(7).value, 0.0);
    CHECK_EQUAL(steps.at(10).value, 0.3);
    CHECK_EQUAL(steps.at(17).value, 1.0);  // so asin is defined there
    CHECK_EQUAL(steps.at(27).value, 2.0);
    const Steps thirds = stepsOf({-1, true}, {1, true}, {1.0 / 3, true});
    CHECK_EQUAL(thirds.at(3).value, 0.0);
    CHECK_EQUAL(thirds.at(6).plain(), pi);
}

TEST(table, multiples) {
    std::string error;
    const auto steps = Steps::multiples({-2, true}, {2, true}, {0.5}, error);
    CHECK(steps.has_value());
    CHECK_EQUAL(steps->count(), 25);
    CHECK_EQUAL(steps->at(0).value, -6.0);
    const auto parts = Steps::multiples({-2, true}, {2, true}, {0.25, true}, error);
    CHECK_EQUAL(parts->count(), 17);
    CHECK_EQUAL(parts->at(0).value, -2.0);
}

TEST(table, refusals) {
    std::string error;
    CHECK(!Steps::make({0}, {1e8}, {1}, error));
    CHECK(error.find("10000000 rows") != std::string::npos);
    CHECK(!Steps::make({0}, {1}, {1e-300}, error));
    CHECK(!Steps::make({-1e308}, {1e308}, {1}, error));
    error.clear();
    CHECK(!Steps::make({1e16}, {1e16 + 10}, {0.5}, error));
    CHECK(error.find("too small") != std::string::npos);
    CHECK(Steps::make({0}, {9999999}, {1}, error).has_value());
    CHECK(!Steps::make({0}, {10000000}, {1}, error));
}

TEST(table, usual_step) {
    const Amount number = usualStep(Meaning::Number, -4, 4);
    CHECK(near(number.value, 0.05, 1e-15) && !number.ofPi);
    const Amount angle = usualStep(Meaning::Radians, -2 * pi, 2 * pi);
    CHECK(near(angle.value, 0.025, 1e-15) && angle.ofPi);
    const Amount degrees = usualStep(Meaning::Degrees, -2 * pi, 2 * pi);
    CHECK(near(degrees.value, 4.5, 1e-15) && !degrees.ofPi);
}

TEST(table, formats) {
    CHECK_EQUAL(tableOf({Function::Sin, Function::Acos}, Unit::Radians, stepsOf({0}, {2}, {0.5}), TableFormat::Csv),
                "x,sin,acos\n0,0,1.57079632679\n0.5,0.479425538604,1.0471975512\n1,0.841470984808,0\n1.5,0.997494986604,\n2,0.909297426826,\n");
    CHECK_EQUAL(tableOf({Function::Tan, Function::Asin}, Unit::Degrees, stepsOf({0}, {90}, {45}), TableFormat::Csv), "x,tan,asin\n0,0,0\n45,1,\n90,,\n");
    CHECK_EQUAL(tableOf({Function::Tan}, Unit::Radians, stepsOf({0}, {1, true}, {0.25, true}), TableFormat::Csv),
                "x,tan\n0,0\n0.785398163397,1\n1.57079632679,\n2.35619449019,-1\n3.14159265359,0\n");
    CHECK_EQUAL(tableOf({Function::Acos}, Unit::Degrees, stepsOf({-1}, {2}, {1.5}), TableFormat::Text),
                "                  x               acos\n                 -1                180\n                0.5                 60\n"
                "                  2                  -\n");
    CHECK_EQUAL(tableOf({}, Unit::Degrees, stepsOf({0}, {1}, {1}), TableFormat::Csv), "x\n0\n1\n");
}

TEST(table, columns_are_straight) {
    const std::string text = tableOf({Function::Sin, Function::Tan, Function::Atan}, Unit::Radians, stepsOf({-1e-5}, {1.1e-5}, {1e-6}), TableFormat::Text);
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) CHECK_EQUAL(line.size(), 4 * 19U);
}
