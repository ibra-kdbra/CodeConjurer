#include "trig/marks.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "trig/text.hpp"

namespace trig {

namespace {

constexpr int smallestPower = -12;
constexpr int largestPower = 12;

double power(int exponent) { return std::pow(10.0, exponent); }

/// All distances that can be used, from small to large.
std::vector<Spacing> spacingsOf(Meaning meaning) {
    std::vector<Spacing> all;
    for (int exponent = smallestPower; exponent <= largestPower; ++exponent) {
        for (int digit : {1, 2, 5}) {
            const double up = exponent > 0 ? digit * power(exponent) : digit;
            const double down = exponent < 0 ? power(-exponent) : 1;
            all.push_back({up, down, false, digit == 2 ? 4 : 5});
        }
    }
    if (meaning == Meaning::Number) return all;
    // The parts of a turn that everybody knows replace the decimal numbers of the same size.
    const std::vector<Spacing> angles = meaning == Meaning::Radians
                                            ? std::vector<Spacing>{{1, 6, true, 2}, {1, 4, true, 3}, {1, 2, true, 6}, {1, 1, true, 12}, {2, 1, true, 8}}
                                            : std::vector<Spacing>{{30, 1, false, 2}, {45, 1, false, 3}, {90, 1, false, 6}, {180, 1, false, 12}, {360, 1, false, 8}};
    const double first = angles.front().size() * 0.5;
    const double last = angles.back().size() * 1.5;
    std::vector<Spacing> mixed;
    for (const Spacing& s : all)
        if (s.size() < first) mixed.push_back(s);
    mixed.insert(mixed.end(), angles.begin(), angles.end());
    for (const Spacing& s : all)
        if (s.size() > last) mixed.push_back(s);
    return mixed;
}

/// How many digits after the point this distance needs.
int decimalsOf(const Spacing& spacing, bool small) {
    const double down = spacing.down * (small ? spacing.parts : 1);
    for (int decimals = 0; decimals < 15; ++decimals) {
        const double scaled = spacing.up / down * power(decimals);
        if (scaled > 0.5 && std::abs(scaled - std::nearbyint(scaled)) < 1e-6 * scaled) return decimals;
    }
    return 15;
}

/// The numbers of the first and the last small mark. A mark that lies on an end apart from rounding belongs to it.
std::pair<double, double> numbersBetween(const Spacing& spacing, Meaning meaning, double low, double high) {
    const double step = toPlane(meaning, spacing.size()) / spacing.parts;
    const auto tolerance = [](double number) { return 1e-9 + 4e-16 * std::abs(number); };
    const double first = low / step;
    const double last = high / step;
    return {std::ceil(first - tolerance(first)), std::floor(last + tolerance(last))};
}

}  // namespace

double toPlane(Meaning meaning, double value) { return meaning == Meaning::Degrees ? value * (pi / 180) : value; }
double fromPlane(Meaning meaning, double place) { return meaning == Meaning::Degrees ? place * (180 / pi) : place; }

Spacing chooseSpacing(Meaning meaning, double low, double high, double pixelsPerUnit, double distance,
                      const std::function<double(const std::string&)>& room, double smallDistance) {
    const std::vector<Spacing> all = spacingsOf(meaning);
    Spacing best = all.back();
    // One number alone does not show the scale. If there would be less than two, they may stand a little closer to each other.
    int visible = 0;
    for (double share : {1.0, 0.75}) {
        if (visible >= 2) break;
        for (const Spacing& spacing : all) {
            const double pixels = toPlane(meaning, spacing.size()) * pixelsPerUnit;
            if (pixels < distance * share) continue;
            // The texts are longest near the ends, or beside the middle where both have the same length.
            const auto [first, last] = numbersBetween(spacing, meaning, low, high);
            const double end = std::floor(last / spacing.parts) * spacing.parts;
            const double begin = std::ceil(first / spacing.parts) * spacing.parts;
            double needed = 0;
            for (double number : {begin, begin + spacing.parts, end - spacing.parts, end})
                if (number >= first && number <= last) needed = std::max(needed, room(markText(spacing, meaning, number)));
            if (pixels < needed * share) continue;
            best = spacing;
            visible = end > begin ? 2 : end == begin ? 1 : 0;
            break;
        }
    }
    // Fewer small marks if they would be too close to each other.
    const double pixels = toPlane(meaning, best.size()) * pixelsPerUnit;
    for (int fewer : {best.parts, best.parts % 4 == 0 ? 4 : best.parts, best.parts % 3 == 0 ? 3 : best.parts, best.parts % 2 == 0 ? 2 : best.parts, 1}) {
        best.parts = fewer;
        if (pixels / fewer >= smallDistance) break;
    }
    return best;
}

std::vector<Mark> marksBetween(const Spacing& spacing, Meaning meaning, double low, double high) {
    std::vector<Mark> marks;
    const auto [first, last] = numbersBetween(spacing, meaning, low, high);
    if (std::max(std::abs(first), std::abs(last)) > 1e15) return marks;  // a double cannot count so far
    for (double number = first; number <= last; ++number) {
        const Amount value = spacing.at(number);
        const double place = std::clamp(toPlane(meaning, value.plain()), low, high);
        marks.push_back({value, place, std::fmod(number, spacing.parts) == 0, number});
        if (marks.size() > 100000) break;
    }
    return marks;
}

std::string markText(const Spacing& spacing, Meaning meaning, double number) {
    if (number == 0) return meaning == Meaning::Degrees ? "0\xc2\xb0" : "0";
    if (!spacing.ofPi) {
        const bool small = std::fmod(number, spacing.parts) != 0;
        const std::string text = withMinusSign(formatFixed(spacing.at(number).value, decimalsOf(spacing, small)));
        return meaning == Meaning::Degrees ? text + "\xc2\xb0" : text;
    }
    long long up = std::llround(std::abs(number) * spacing.up);
    long long down = std::llround(spacing.down) * spacing.parts;
    const long long common = std::gcd(up, down);
    up /= common;
    down /= common;
    std::string text = number < 0 ? "\xe2\x88\x92" : "";
    if (up != 1) text += std::to_string(up);
    text += "\xcf\x80";
    if (down != 1) text += "/" + std::to_string(down);
    return text;
}

}  // namespace trig
