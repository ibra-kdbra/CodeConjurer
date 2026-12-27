#include "tones.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace pong {
namespace {

struct Recipe {
    double pitch; // Hz at the beginning
    double lastPitch; // Hz at the end
    double seconds;
};

Recipe recipeOf(Tone tone) {
    switch (tone) {
    case Tone::Paddle:
        return {520, 520, 0.07};
    case Tone::Wall:
        return {260, 260, 0.06};
    case Tone::Point:
        break;
    }
    return {390, 130, 0.35};
}

} // namespace

std::vector<std::int16_t> makeTone(Tone tone) {
    constexpr double kTurn = 2 * 3.14159265358979323846;
    constexpr double kLoudness = 9000; // three voices together stay below the limit
    constexpr double kFade = 0.005; // seconds at both ends, against clicks
    const Recipe recipe = recipeOf(tone);
    const auto count = static_cast<std::size_t>(recipe.seconds * kSampleRate);
    std::vector<std::int16_t> samples(count);
    double angle = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const double time = static_cast<double>(i) / kSampleRate;
        const double part = static_cast<double>(i) / static_cast<double>(count);
        // The first partials of a square wave: they sound like an old machine, without its hiss.
        const double wave = std::sin(angle) + std::sin(3 * angle) / 3 + std::sin(5 * angle) / 5;
        const double fade = std::min({1.0, time / kFade, (recipe.seconds - time) / kFade});
        samples[i] = static_cast<std::int16_t>(std::lround(kLoudness * wave * fade * (1 - 0.6 * part)));
        angle = std::fmod(angle + kTurn * (recipe.pitch + (recipe.lastPitch - recipe.pitch) * part) / kSampleRate, kTurn);
    }
    return samples;
}

Mixer::Mixer() {
    for (std::size_t i = 0; i < kToneCount; ++i) {
        voices_[i].samples = makeTone(static_cast<Tone>(i));
        voices_[i].next = voices_[i].samples.size();
    }
}

void Mixer::start(Tone tone) {
    voices_[static_cast<std::size_t>(tone)].next = 0;
}

void Mixer::mix(std::int16_t* samples, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        int sum = 0;
        for (Voice& voice : voices_) {
            if (voice.next < voice.samples.size()) {
                sum += voice.samples[voice.next++];
            }
        }
        samples[i] = static_cast<std::int16_t>(std::clamp<int>(sum, std::numeric_limits<std::int16_t>::min(),
                                                               std::numeric_limits<std::int16_t>::max()));
    }
}

} // namespace pong
