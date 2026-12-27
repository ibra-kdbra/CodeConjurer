#include "tones.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <set>

using namespace pong;

namespace {

const std::vector<Tone> kTones{Tone::Paddle, Tone::Wall, Tone::Point};

// The pitch at the beginning, from the changes of the sign.
double pitchOf(const std::vector<std::int16_t>& samples) {
    int rises = 0;
    const std::size_t count = kSampleRate / 20;
    for (std::size_t i = 1; i < count; ++i) {
        rises += samples[i - 1] <= 0 && samples[i] > 0;
    }
    return rises * 20.0;
}

} // namespace

TEST(Tones, ShortDifferentAndWithoutClicks) {
    std::set<int> pitches;
    for (const Tone tone : kTones) {
        const std::vector<std::int16_t> samples = makeTone(tone);
        const double seconds = static_cast<double>(samples.size()) / kSampleRate;
        EXPECT_GE(seconds, 0.05);
        EXPECT_LT(seconds, 0.4);
        int loudest = 0;
        for (const int sample : samples) {
            loudest = std::max(loudest, std::abs(sample));
        }
        EXPECT_GT(loudest, 5000);
        EXPECT_LT(loudest * 3, std::numeric_limits<std::int16_t>::max()) << "all three together";
        for (std::size_t i = 0; i < 20; ++i) {
            EXPECT_LT(std::abs(samples[i]), loudest / 5);
            EXPECT_LT(std::abs(samples[samples.size() - 1 - i]), loudest / 5);
        }
        EXPECT_LT(std::abs(samples.front()), 100);
        EXPECT_LT(std::abs(samples.back()), 100);
        pitches.insert(static_cast<int>(pitchOf(samples) / 50));
    }
    EXPECT_EQ(pitches.size(), 3U);
}

TEST(Mixer, SilenceToneSilence) {
    Mixer mixer;
    std::vector<std::int16_t> samples(kSampleRate, 77);
    mixer.mix(samples.data(), samples.size());
    EXPECT_TRUE(std::all_of(samples.begin(), samples.end(), [](int sample) { return sample == 0; }));

    mixer.start(Tone::Wall);
    const std::vector<std::int16_t> tone = makeTone(Tone::Wall);
    // In pieces, as a sound device asks for them.
    for (std::size_t begin = 0; begin < samples.size(); begin += 480) {
        mixer.mix(samples.data() + begin, 480);
    }
    EXPECT_TRUE(std::equal(tone.begin(), tone.end(), samples.begin()));
    EXPECT_TRUE(std::all_of(samples.begin() + static_cast<long>(tone.size()), samples.end(),
                            [](int sample) { return sample == 0; }));
}

TEST(Mixer, SeveralTonesAtOnce) {
    Mixer mixer;
    std::vector<std::vector<std::int16_t>> tones;
    for (const Tone tone : kTones) {
        tones.push_back(makeTone(tone));
        mixer.start(tone);
    }
    std::vector<std::int16_t> samples(kSampleRate / 2);
    mixer.mix(samples.data(), samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        int sum = 0;
        for (const auto& tone : tones) {
            sum += i < tone.size() ? tone[i] : 0;
        }
        ASSERT_EQ(samples[i], sum);
    }
}
