#include "trig/functions.hpp"

#include <cmath>

#include "trig/text.hpp"

namespace trig {

namespace {

struct Names {
    const char* shortName;
    const char* longName;
    char key;
};

constexpr Names names[] = {
    {"sin", "sine", 's'},     {"cos", "cosine", 'c'},     {"tan", "tangent", 't'},
    {"asin", "arc sine", 'i'}, {"acos", "arc cosine", 'o'}, {"atan", "arc tangent", 'a'},
};

const Names& namesOf(Function f) { return names[index(f)]; }

/// The sine of n times 15 degrees. Symmetric angles get exactly the same digits, so tan(45 degrees) is exactly 1.
double sineOfStep(int n) {
    n = ((n % 24) + 24) % 24;
    if (n >= 12) return -sineOfStep(n - 12);
    if (n > 6) n = 12 - n;
    switch (n) {
        case 0: return 0;
        case 1: return (std::sqrt(6.0) - std::sqrt(2.0)) / 4;
        case 2: return 0.5;
        case 3: return std::sqrt(0.5);
        case 4: return std::sqrt(0.75);
        case 5: return (std::sqrt(6.0) + std::sqrt(2.0)) / 4;
        default: return 1;
    }
}

std::optional<double> atStep(Function f, int n) {
    const double sine = sineOfStep(n);
    const double cosine = sineOfStep(n + 6);
    if (f == Function::Sin) return sine;
    if (f == Function::Cos) return cosine;
    if (cosine == 0) return std::nullopt;
    return sine / cosine;
}

double atRadians(Function f, double x) { return f == Function::Sin ? std::sin(x) : f == Function::Cos ? std::cos(x) : std::tan(x); }

/// The value at a number of right angles and a rest. The rest is small, so that all digits are right also beside a zero: sin(180.0000001
/// degrees) comes from the sine of 0.0000001 degrees and not from the difference of two large numbers.
double atRest(Function f, double rightAngles, double rest) {
    const int quadrant = (static_cast<int>(rightAngles) % 4 + 4) % 4;
    if (f == Function::Tan) return quadrant % 2 == 0 ? std::tan(rest) : -1 / std::tan(rest);
    const int turned = (quadrant + (f == Function::Cos ? 1 : 0)) % 4;
    const double value = turned % 2 == 0 ? std::sin(rest) : std::cos(rest);
    return turned < 2 ? value : -value;
}

std::optional<double> direct(Function f, Amount x, Unit unit) {
    if (unit == Unit::Degrees) {
        const double turn = std::fmod(x.plain(), 360);  // exact
        if (std::fmod(turn, 15) == 0) return atStep(f, static_cast<int>(turn / 15));
        const double rest = std::remainder(turn, 90);  // exact, too
        return atRest(f, std::nearbyint((turn - rest) / 90), rest * pi / 180);
    }
    if (x.ofPi) {
        const double turn = std::fmod(x.value, 2);
        const double steps = turn * 12;
        const double nearest = std::nearbyint(steps);
        // A third or a twelfth has no exact form. What is as close as the rounding of x is meant to be the multiple.
        if (std::abs(steps - nearest) <= 1e-14 * std::fmax(1, std::abs(x.value * 12))) return atStep(f, static_cast<int>(nearest));
        const double rest = std::remainder(turn, 0.5);
        return atRest(f, std::nearbyint((turn - rest) * 2), rest * pi);
    }
    return x.value == 0 ? atStep(f, 0) : atRadians(f, x.value);
}

}  // namespace

const char* shortName(Function f) { return namesOf(f).shortName; }
const char* longName(Function f) { return namesOf(f).longName; }
char keyOf(Function f) { return namesOf(f).key; }

std::optional<Function> functionNamed(std::string_view name) {
    for (Function f : allFunctions)
        if (name == shortName(f)) return f;
    return std::nullopt;
}

std::optional<double> evaluate(Function f, Amount x, Unit unit) {
    const double number = x.plain();
    if (!std::isfinite(number)) return std::nullopt;
    if (!isInverse(f)) return direct(f, x, unit);
    if (f != Function::Atan && std::abs(number) > 1) return std::nullopt;
    const double angle = f == Function::Asin ? std::asin(number) : f == Function::Acos ? std::acos(number) : std::atan(number);
    if (unit == Unit::Radians) return angle;
    const double degrees = angle * (180 / pi);
    const double nearest = std::nearbyint(degrees / 15) * 15;
    return std::abs(degrees - nearest) <= 5e-14 ? nearest : degrees;
}

std::optional<Amount> parseAmount(std::string_view text, bool allowPi) {
    const std::size_t at = text.find("pi");
    if (at == std::string_view::npos || !allowPi) {
        const auto number = parseDecimal(text);
        if (!number) return std::nullopt;
        return Amount{*number, false};
    }
    std::string_view before = text.substr(0, at);
    std::string_view after = text.substr(at + 2);
    double value = 1;
    if (before == "-") {
        value = -1;
    } else if (!before.empty() && before != "+") {
        const auto factor = parseDecimal(before);
        if (!factor) return std::nullopt;
        value = *factor;
    }
    if (!after.empty()) {
        if (after.front() != '/') return std::nullopt;
        after.remove_prefix(1);
        const auto divisor = parseDecimal(after);
        if (!divisor || after.front() == '+' || after.front() == '-' || *divisor == 0) return std::nullopt;
        value /= *divisor;
    }
    if (!std::isfinite(value * pi)) return std::nullopt;
    return Amount{value, true};
}

}  // namespace trig
