#include "tones.h"

#include <algorithm>
#include <cmath>

namespace snake {

namespace {

struct Note {
    double from;    // Hz
    double to;      // Hz
    double seconds;
    double loudness;
};

void add(std::vector<std::int16_t>& samples, const Note& note)
{
    constexpr double turn = 6.283185307179586;
    const auto count = static_cast<std::size_t>(note.seconds * tone_rate);
    double phase = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const double part = static_cast<double>(i) / static_cast<double>(count);
        phase += turn * (note.from + (note.to - note.from) * part) / tone_rate;
        // A second wave makes the tone less thin; it swells and fades so that nothing clicks.
        const double wave = 0.75 * std::sin(phase) + 0.25 * std::sin(2 * phase);
        const double envelope = std::min(1.0, 20 * part) * (1 - part) * (1 - part);
        samples.push_back(static_cast<std::int16_t>(32000 * note.loudness * envelope * wave));
    }
}

} // namespace

std::vector<std::int16_t> tone(Sound sound)
{
    std::vector<std::int16_t> samples;
    switch (sound) {
    case Sound::move:
        add(samples, {520, 520, 0.05, 0.25});
        break;
    case Sound::choose:
        add(samples, {520, 780, 0.09, 0.35});
        break;
    case Sound::eat:
        add(samples, {440, 880, 0.12, 0.5});
        break;
    case Sound::crash:
        add(samples, {330, 60, 0.5, 0.7});
        break;
    case Sound::win:
        add(samples, {523, 523, 0.15, 0.5});
        add(samples, {659, 659, 0.15, 0.5});
        add(samples, {784, 784, 0.4, 0.5});
        break;
    }
    return samples;
}

} // namespace snake
