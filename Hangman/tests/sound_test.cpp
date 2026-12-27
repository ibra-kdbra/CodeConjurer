#include "sound.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

using namespace hangman;

namespace {

// The strongest tone in a part of the sound, found by comparing it with waves of every half tone.
double pitch(const std::vector<std::int16_t>& samples, double from, double to) {
    const auto first = static_cast<std::size_t>(from * kSampleRate);
    const auto last = std::min(samples.size(), static_cast<std::size_t>(to * kSampleRate));
    double best = 0;
    double bestPower = 0;
    for (double hertz = 100; hertz < 1000; hertz *= std::pow(2.0, 1.0 / 12)) {
        double real = 0;
        double imaginary = 0;
        for (std::size_t i = first; i < last; ++i) {
            const double angle = 6.283185307179586 * hertz * static_cast<double>(i) / kSampleRate;
            real += samples[i] * std::cos(angle);
            imaginary += samples[i] * std::sin(angle);
        }
        const double power = real * real + imaginary * imaginary;
        if (power > bestPower) {
            bestPower = power;
            best = hertz;
        }
    }
    return best;
}

} // namespace

TEST(Sounds, AreShortAndWithoutClicks) {
    for (Sound sound : kAllSounds) {
        const auto samples = soundSamples(sound);
        ASSERT_GT(samples.size(), kSampleRate / 50);
        EXPECT_LT(samples.size(), kSampleRate * 3 / 2) << "1.5 seconds";
        EXPECT_LT(std::abs(samples.front()), 100);
        EXPECT_LT(std::abs(samples.back()), 100);
        int peak = 0;
        int greatestStep = 0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            peak = std::max(peak, std::abs(static_cast<int>(samples[i])));
            if (i > 0) {
                greatestStep = std::max(greatestStep, std::abs(samples[i] - samples[i - 1]));
            }
        }
        EXPECT_GT(peak, 3000) << "can be heard";
        EXPECT_LT(peak, 32000) << "is not cut off";
        EXPECT_LT(greatestStep, 4000);
    }
}

TEST(Sounds, AllDiffer) {
    std::set<std::vector<std::int16_t>> all;
    for (Sound sound : kAllSounds) {
        all.insert(soundSamples(sound));
    }
    EXPECT_EQ(all.size(), std::size(kAllSounds));
}

TEST(Sounds, WinRisesAndLossFalls) {
    const auto won = soundSamples(Sound::Won);
    EXPECT_LT(pitch(won, 0, 0.12), pitch(won, 0.6, 1.0));
    const auto lost = soundSamples(Sound::Lost);
    EXPECT_GT(pitch(lost, 0, 0.2), pitch(lost, 0.95, 1.3));
}
