#include "waveform.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace nodewise::detail {

namespace {

constexpr double infinity = std::numeric_limits<double>::infinity();
constexpr double pi = 3.14159265358979323846;
constexpr double steps_per_period = 100;
constexpr double steps_per_time_constant = 20;

double or_step(double time, double print_step) { return time > 0 ? time : print_step; }

double value_of(const std::monostate&, double, double) { return 0; }

double value_of(const SineWave& wave, double time, double) {
    const double running = std::max(0.0, time - wave.delay);
    const double angle = 2 * pi * (std::fmod(wave.frequency * running, 1.0) + wave.phase / 360);
    return wave.offset + wave.amplitude * std::sin(angle) * std::exp(-running * wave.damping);
}

double value_of(const PulseWave& wave, double time, double print_step) {
    double running = time - wave.delay;
    if (running <= 0) return wave.low;
    if (wave.period) running -= std::floor(running / *wave.period) * *wave.period;
    const double rise = or_step(wave.rise, print_step);
    const double fall = or_step(wave.fall, print_step);
    if (running < rise) return wave.low + (wave.high - wave.low) * (running / rise);
    if (!wave.width || running <= rise + *wave.width) return wave.high;
    const double falling = running - rise - *wave.width;
    if (falling < fall) return wave.high + (wave.low - wave.high) * (falling / fall);
    return wave.low;
}

double value_of(const ExponentialWave& wave, double time, double print_step) {
    const double rise_time = or_step(wave.rise_time, print_step);
    double value = wave.low;
    if (time > wave.rise_delay) value -= (wave.high - wave.low) * std::expm1(-(time - wave.rise_delay) / rise_time);
    if (wave.fall_delay && time > *wave.fall_delay)
        value += (wave.high - wave.low) * std::expm1(-(time - *wave.fall_delay) / wave.fall_time.value_or(rise_time));
    return value;
}

double value_of(const PiecewiseLinearWave& wave, double time, double) {
    const auto& points = wave.points;
    const auto after = std::upper_bound(points.begin(), points.end(), time,
                                        [](double wanted, const auto& point) { return wanted < point.first; });
    if (after == points.begin()) return points.front().second;
    if (after == points.end()) return points.back().second;
    const auto before = after - 1;
    return before->second + (after->second - before->second) * ((time - before->first) / (after->first - before->first));
}

double slope_of(const std::monostate&, double, double) { return 0; }

double slope_of(const SineWave& wave, double time, double) {
    const double running = time - wave.delay;
    if (running < 0) return 0;
    const double angle = 2 * pi * (std::fmod(wave.frequency * running, 1.0) + wave.phase / 360);
    return wave.amplitude * std::exp(-running * wave.damping) *
           (2 * pi * wave.frequency * std::cos(angle) - wave.damping * std::sin(angle));
}

double slope_of(const PulseWave& wave, double time, double print_step) {
    double running = time - wave.delay;
    if (running < 0) return 0;
    if (wave.period) running -= std::floor(running / *wave.period) * *wave.period;
    const double rise = or_step(wave.rise, print_step);
    const double fall = or_step(wave.fall, print_step);
    if (running < rise) return (wave.high - wave.low) / rise;
    if (!wave.width || running < rise + *wave.width || running >= rise + *wave.width + fall) return 0;
    return (wave.low - wave.high) / fall;
}

double slope_of(const ExponentialWave& wave, double time, double print_step) {
    const double rise_time = or_step(wave.rise_time, print_step);
    const double fall_time = wave.fall_time.value_or(rise_time);
    double slope = 0;
    if (time >= wave.rise_delay) slope += std::exp(-(time - wave.rise_delay) / rise_time) / rise_time;
    if (wave.fall_delay && time >= *wave.fall_delay) slope -= std::exp(-(time - *wave.fall_delay) / fall_time) / fall_time;
    return slope * (wave.high - wave.low);
}

double slope_of(const PiecewiseLinearWave& wave, double time, double) {
    const auto& points = wave.points;
    const auto after = std::upper_bound(points.begin(), points.end(), time,
                                        [](double wanted, const auto& point) { return wanted < point.first; });
    if (after == points.begin() || after == points.end()) return 0;
    const auto before = after - 1;
    return (after->second - before->second) / (after->first - before->first);
}

double corner_of(const std::monostate&, double, double) { return infinity; }

double corner_of(const SineWave& wave, double from, double) { return wave.delay >= from ? wave.delay : infinity; }

double corner_of(const PulseWave& wave, double from, double print_step) {
    const double rise = or_step(wave.rise, print_step);
    std::vector<double> offsets = {0, rise};
    if (wave.width) {
        offsets.push_back(rise + *wave.width);
        offsets.push_back(rise + *wave.width + or_step(wave.fall, print_step));
    }
    const double period = wave.period.value_or(0);
    // Begin one period early: the quotient may have been rounded up.
    double cycle = period > 0 ? std::max(0.0, std::floor((from - wave.delay) / period) - 1) : 0;
    for (int tries = 0; tries < 4; ++tries, ++cycle) {
        for (const double offset : offsets) {
            const double corner = wave.delay + cycle * period + offset;
            if (corner >= from) return corner;
        }
        if (period <= 0) break;
    }
    return infinity;
}

double corner_of(const ExponentialWave& wave, double from, double) {
    if (wave.rise_delay >= from) return wave.rise_delay;
    return wave.fall_delay && *wave.fall_delay >= from ? *wave.fall_delay : infinity;
}

double corner_of(const PiecewiseLinearWave& wave, double from, double) {
    const auto found = std::lower_bound(wave.points.begin(), wave.points.end(), from,
                                        [](const auto& point, double wanted) { return point.first < wanted; });
    return found == wave.points.end() ? infinity : found->first;
}

// While an exponential still changes noticeably, steps are bound to its time constant.
double decay_step(double since_start, double time_constant) {
    return since_start >= 0 && since_start < 40 * time_constant ? time_constant / steps_per_time_constant : infinity;
}

}  // namespace

double value_at(const Waveform& waveform, double time, double print_step) {
    return std::visit([&](const auto& wave) { return value_of(wave, time, print_step); }, waveform);
}

double rest_value(const Source& source) { return source.dc ? *source.dc : value_at(source.waveform, 0, 1); }

double running_value(const Source& source, double time, double print_step) {
    if (std::holds_alternative<std::monostate>(source.waveform)) return source.dc.value_or(0);
    return value_at(source.waveform, time, print_step);
}

double running_slope(const Source& source, double time, double print_step) {
    return std::visit([&](const auto& wave) { return slope_of(wave, time, print_step); }, source.waveform);
}

double next_corner(const Waveform& waveform, double from, double print_step) {
    return std::visit([&](const auto& wave) { return corner_of(wave, from, print_step); }, waveform);
}

double longest_smooth_step(const Waveform& waveform, double time, double print_step) {
    if (const auto* sine = std::get_if<SineWave>(&waveform)) {
        if (time < sine->delay) return infinity;
        const double by_damping = sine->damping > 0 ? decay_step(time - sine->delay, 1 / sine->damping) : infinity;
        return std::min(1 / (steps_per_period * sine->frequency), by_damping);
    }
    if (const auto* wave = std::get_if<ExponentialWave>(&waveform)) {
        const double rise_time = or_step(wave->rise_time, print_step);
        const double rising = decay_step(time - wave->rise_delay, rise_time);
        return wave->fall_delay ? std::min(rising, decay_step(time - *wave->fall_delay, wave->fall_time.value_or(rise_time)))
                                : rising;
    }
    return infinity;
}

double forced_steps(const Waveform& waveform, double duration) {
    if (const auto* sine = std::get_if<SineWave>(&waveform))
        return steps_per_period * sine->frequency * std::max(0.0, duration - sine->delay);
    if (const auto* pulse = std::get_if<PulseWave>(&waveform))
        return pulse->period ? 16 * std::max(0.0, duration - pulse->delay) / *pulse->period : 0;
    return 0;
}

}  // namespace nodewise::detail
