#include "trig/table.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "trig/lettering.hpp"
#include "trig/text.hpp"

namespace trig {

namespace {

/// The power of ten that makes all numbers whole, or nothing if there is none.
std::optional<double> divisorFor(std::initializer_list<double> numbers) {
    const auto isWhole = [](double value) {
        const double off = std::abs(value - std::nearbyint(value));
        return off <= 1e-15 * std::abs(value) && off < 1e-3;
    };
    double factor = 1;
    for (int decimals = 0; decimals <= 15; ++decimals, factor *= 10)
        if (std::all_of(numbers.begin(), numbers.end(), [&](double n) { return isWhole(n * factor); })) return factor;
    return std::nullopt;
}

}  // namespace

std::optional<Steps> Steps::make(Amount low, Amount high, Amount step, std::string& error) {
    Steps steps;
    // Multiples of pi stay multiples of pi. 0 is one, too.
    steps.ofPi_ = step.ofPi && (low.ofPi || low.value == 0);
    const auto inUnit = [&](Amount a) { return steps.ofPi_ ? (a.ofPi ? a.value : a.value / pi) : a.plain(); };
    const double first = inUnit(low), last = inUnit(high), size = inUnit(step);
    const double rows = (last - first) / size;
    if (!(rows * (1 + 1e-12) + 1e-9 < mostRows)) {
        error = "the table would have more than " + std::to_string(static_cast<long long>(mostRows)) + " rows";
        return std::nullopt;
    }
    // With whole numbers the last row is certain. Otherwise it belongs to the table if only rounding can have moved it past the end.
    const auto all = divisorFor({first, last, size});
    const auto whole = [](double number, double divisor) { return std::nearbyint(number * divisor); };
    const double complete = all ? std::floor((whole(last, *all) - whole(first, *all)) / whole(size, *all)) : std::floor(rows * (1 + 1e-12) + 1e-9);
    steps.count_ = static_cast<long long>(complete) + 1;
    const double largest = std::max(std::abs(first), std::abs(last));
    if (steps.count_ > 1 && (largest - size == largest || first + size == first)) {
        error = "the step is too small for numbers of this size";
        return std::nullopt;
    }
    steps.first_ = first;
    steps.step_ = size;
    if (const auto divisor = divisorFor({first, size})) {
        steps.divisor_ = *divisor;
        steps.first_ = whole(first, *divisor);
        steps.step_ = whole(size, *divisor);
    }
    return steps;
}

std::optional<Steps> Steps::multiples(Amount low, Amount high, Amount step, std::string& error) {
    const double ratio = low.ofPi && step.ofPi ? low.value / step.value : low.plain() / step.plain();
    const double first = std::ceil(ratio - 1e-9);
    return make({first * step.value, step.ofPi}, high, step, error);
}

Amount Steps::at(long long i) const {
    const double value = (first_ + static_cast<double>(i) * step_) / divisor_;
    // Without a common divisor the sum may miss 0 by its rounding.
    return {std::abs(value) < 1e-9 * step_ / divisor_ ? 0 : value, ofPi_};
}

Amount usualStep(Meaning meaning, double low, double high) {
    // Beyond the ranges that a picture can show: 100 to 1000 rows.
    const double range = high - low;
    if (range < 1e-8 || range > 1e10) return {std::pow(10, std::floor(std::log10(range)) - 2)};
    constexpr double pixels = 1280;
    const auto room = [](const std::string& text) { return textWidth(text, 13) * 1.5 + 8; };
    const Spacing spacing = chooseSpacing(meaning, low, high, pixels / (high - low), 60, room, 7);
    return {spacing.up / spacing.down / 10, spacing.ofPi};
}

void writeTable(const std::vector<Function>& functions, Unit unit, const Steps& steps, TableFormat format, OutputFile& file) {
    constexpr std::size_t columnWidth = 19;  // for "-1.23456789012e-05" and a space
    // Twelve digits, or as many as neighbouring numbers in the first column need to look different.
    const double largest = std::max(std::abs(steps.at(0).plain()), std::abs(steps.at(steps.count() - 1).plain()));
    const double distance = steps.count() > 1 ? steps.at(1).plain() - steps.at(0).plain() : largest;
    const int digits = largest > 0 ? std::clamp(static_cast<int>(std::ceil(std::log10(largest / distance))) + 1, 12, 17) : 12;
    std::string line;
    const auto add = [&](const std::string& field, bool first) {
        if (format == TableFormat::Text) line.append(field.size() < columnWidth ? columnWidth - field.size() : first ? 0 : 1, ' ');
        else if (!first) line += ',';
        line += field;
    };
    add("x", true);
    for (Function f : functions) add(shortName(f), false);
    line += '\n';
    for (long long i = 0; i < steps.count() && file.good(); ++i) {
        const Amount x = steps.at(i);
        add(formatNumber(x.plain(), digits), true);
        for (Function f : functions) {
            const auto value = evaluate(f, x, unit);
            add(value ? formatNumber(*value) : format == TableFormat::Text ? "-" : "", false);
        }
        line += '\n';
        if (line.size() > 60000) {
            file.write(line);
            line.clear();
        }
    }
    file.write(line);
}

}  // namespace trig
