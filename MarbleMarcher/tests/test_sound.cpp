// The calculated sounds and the mixer, without a sound device.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <thread>

#include "core/sound.hpp"
#include "folder.hpp"

namespace marble {
namespace {

float loudest(const std::vector<float>& samples) {
    float peak = 0;
    for (const float s : samples) peak = std::max(peak, std::abs(s));
    return peak;
}

std::vector<float> deliver(Mixer& mixer, int frames, int block = 512) {
    std::vector<float> samples(static_cast<std::size_t>(frames));
    for (int at = 0; at < frames; at += block) mixer.fill(samples.data() + at, std::min(block, frames - at));
    return samples;
}

void expectGood(const std::vector<float>& samples) {
    for (const float s : samples) {
        ASSERT_TRUE(std::isfinite(s));
        ASSERT_LE(std::abs(s), 1.0f);
    }
}

TEST(Sound, EverySoundCanBeHeard) {
    std::set<std::vector<float>> different;
    for (std::size_t i = 0; i < soundCount; ++i) {
        const std::vector<float> samples = makeSound(static_cast<Sound>(i));
        expectGood(samples);
        EXPECT_GT(loudest(samples), 0.1f) << i;
        EXPECT_GT(samples.size(), static_cast<std::size_t>(sampleRate / 50)) << i;
        EXPECT_LT(samples.size(), static_cast<std::size_t>(sampleRate * 4)) << i;
        // Neither beginning nor end is a jump that crackles.
        EXPECT_LT(std::abs(samples.front()), 0.05f) << i;
        EXPECT_LT(std::abs(samples.back()), 0.05f) << i;
        EXPECT_EQ(samples, makeSound(static_cast<Sound>(i)));
        different.insert(samples);
    }
    EXPECT_EQ(different.size(), soundCount);
}

TEST(Sound, BouncesHaveThreeStrengths) {
    std::set<Sound> found;
    Sound before = Sound::bounceSoft;
    for (double hit = quietestBounce; hit < 100; hit += 0.5) {
        const Sound now = bounceSound(hit);
        EXPECT_GE(static_cast<int>(now), static_cast<int>(before));
        before = now;
        found.insert(now);
    }
    EXPECT_EQ(found.size(), 3u);
}

TEST(Sound, TunesAreLongerThanAMinuteAndDifferent) {
    EXPECT_GE(tuneCount, 3);
    std::set<std::uint64_t> sums;
    for (int i = 0; i < tuneCount; ++i) {
        const Tune& piece = tune(i);
        EXPECT_GT(piece.length, 60 * std::int64_t{sampleRate}) << i;
        EXPECT_GT(piece.notes.size(), 60u);
        EXPECT_TRUE(std::is_sorted(piece.notes.begin(), piece.notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; }));
        std::uint64_t sum = 0;  // a hash, it may wrap round
        for (const Tune::Note& note : piece.notes) {
            EXPECT_GE(note.start, 0);
            EXPECT_LT(note.start, piece.length);
            EXPECT_GT(note.frequency, 25);
            EXPECT_LT(note.frequency, 5000);
            sum = sum * 31 + static_cast<std::uint64_t>(std::lround(note.frequency * 10) + note.start);
        }
        sums.insert(sum);
        // The second half is not the first one again.
        std::vector<std::pair<std::int64_t, float>> first, second;
        for (const Tune::Note& note : piece.notes) {
            (note.start < piece.length / 2 ? first : second).emplace_back(note.start % (piece.length / 2), note.frequency);
        }
        EXPECT_NE(first, second) << i;
    }
    EXPECT_EQ(sums.size(), static_cast<std::size_t>(tuneCount));
}

TEST(Mixer, MusicPlaysAndRepeatsWithoutAJump) {
    Mixer mixer;
    mixer.volumes(100, 100);
    mixer.music(0);
    const std::vector<float> samples = deliver(mixer, static_cast<int>(tune(0).length) + 5 * sampleRate, 4096);
    expectGood(samples);
    const int second = sampleRate;
    for (std::size_t at = static_cast<std::size_t>(second); at + static_cast<std::size_t>(2 * second) < samples.size(); at += static_cast<std::size_t>(2 * second)) {
        const std::vector<float> part(samples.begin() + static_cast<std::ptrdiff_t>(at), samples.begin() + static_cast<std::ptrdiff_t>(at) + 2 * second);
        EXPECT_GT(loudest(part), 0.005f) << at / sampleRate << " s";
    }
    float jump = 0;
    for (std::size_t i = 1; i < samples.size(); ++i) jump = std::max(jump, std::abs(samples[i] - samples[i - 1]));
    EXPECT_LT(jump, 0.2f);
}

TEST(Mixer, MusicThatIsOffStaysOff) {
    Mixer mixer;
    mixer.volumes(0, 80);
    mixer.music(0);
    deliver(mixer, sampleRate);  // the volume glides to its new value
    for (int level = 0; level < 4; ++level) {
        mixer.music(level);  // the next level with another tune
        mixer.quietMusic(level % 2 == 0);
        EXPECT_EQ(loudest(deliver(mixer, 3 * sampleRate)), 0) << level;
    }
    mixer.play(Sound::goal);  // sounds have their own volume
    EXPECT_GT(loudest(deliver(mixer, sampleRate)), 0.05f);
    mixer.volumes(0, 0);
    mixer.play(Sound::goal);
    deliver(mixer, 100);
    EXPECT_EQ(loudest(deliver(mixer, sampleRate)), 0);
}

// Devices swallow the first moments: a sound that is ordered at once must come after them, and as a whole.
TEST(Mixer, TheFirstSoundIsComplete) {
    Mixer mixer;
    mixer.volumes(0, 100);
    mixer.play(Sound::count);
    const std::vector<float> heard = deliver(mixer, sampleRate * 2);
    const std::vector<float> sound = makeSound(Sound::count);
    for (std::size_t i = 0; i < static_cast<std::size_t>(Mixer::leadIn); ++i) ASSERT_EQ(heard[i], 0);
    // It is there from its first to its last sample.
    double same = 0, own = 0, all = 0;
    const auto start = static_cast<std::size_t>(std::find_if(heard.begin(), heard.end(), [](float s) { return s != 0; }) - heard.begin());
    const auto first = static_cast<std::size_t>(std::find_if(sound.begin(), sound.end(), [](float s) { return s != 0; }) - sound.begin());
    ASSERT_GE(start, static_cast<std::size_t>(Mixer::leadIn));
    for (std::size_t i = first; i < sound.size(); ++i) {
        const double h = heard[start + i - first];
        same += h * sound[i];
        own += sound[i] * sound[i];
        all += h * h;
    }
    EXPECT_GT(same / std::sqrt(own * all), 0.99);
}

TEST(Mixer, ATremblingMarbleMakesAtMostTenBouncesPerSecond) {
    Mixer trembling, tenOnly;
    int allowed = 0;
    for (Mixer* mixer : {&trembling, &tenOnly}) {
        mixer->volumes(0, 100);
        deliver(*mixer, sampleRate);
    }
    std::vector<float> a, b;
    for (int step = 0; step < 60; ++step) {
        trembling.bounce(20, step);
        if (step % 6 == 0) {
            tenOnly.bounce(20, step);
            ++allowed;
        }
        const auto pieceA = deliver(trembling, sampleRate / 60), pieceB = deliver(tenOnly, sampleRate / 60);
        a.insert(a.end(), pieceA.begin(), pieceA.end());
        b.insert(b.end(), pieceB.begin(), pieceB.end());
    }
    EXPECT_EQ(allowed, 10);
    EXPECT_EQ(a, b);
    // A new attempt starts with step 0 again and must not be silent.
    trembling.bounce(20, 0);
    EXPECT_GT(loudest(deliver(trembling, sampleRate / 4)), 0.01f);
}

TEST(Mixer, ManyOrdersWithoutADeviceDoNoHarm) {
    Mixer mixer;
    for (int i = 0; i < 100000; ++i) mixer.play(Sound::click);
    mixer.music(2);
    mixer.volumes(100, 100);
    mixer.deviceStarts();
    const std::vector<float> samples = deliver(mixer, sampleRate * 3);
    expectGood(samples);
}

TEST(Mixer, TheGameAndTheDeviceMayWorkAtTheSameTime) {
    Mixer mixer;
    std::atomic<bool> done{false};
    std::thread device([&] {
        std::vector<float> samples(256);
        while (!done) {
            mixer.fill(samples.data(), static_cast<int>(samples.size()));
            for (const float s : samples) ASSERT_LE(std::abs(s), 1.0f);
        }
    });
    for (int i = 0; i < 20000; ++i) {
        mixer.play(static_cast<Sound>(i % static_cast<int>(soundCount)));
        mixer.volumes(i % 101, 100 - i % 101);
        mixer.music(i / 500 % (tuneCount + 1) - 1);
        mixer.quietMusic(i % 7 == 0);
        mixer.bounce(i % 50, i);
    }
    done = true;
    device.join();
}

TEST(Sound, AWaveFileHoldsTheSamples) {
    const testing_files::Folder folder;
    const std::vector<float> samples{0, 0.5f, -0.5f, 1, -1, 2, -2};
    saveWave(samples, folder / "a.wav");
    const std::string file = testing_files::contents(folder / "a.wav");
    ASSERT_EQ(file.size(), 44 + 2 * samples.size());
    EXPECT_EQ(file.substr(0, 4), "RIFF");
    EXPECT_EQ(file.substr(8, 8), "WAVEfmt ");
    const auto at = [&](std::size_t i) {
        return static_cast<std::int16_t>(static_cast<unsigned char>(file[44 + 2 * i]) | static_cast<unsigned char>(file[45 + 2 * i]) << 8);
    };
    EXPECT_EQ(at(0), 0);
    EXPECT_NEAR(at(1), 16384, 1);
    EXPECT_NEAR(at(2), -16384, 1);
    EXPECT_EQ(at(3), 32767);
    EXPECT_EQ(at(5), at(3));  // limited, not wrapped round
    EXPECT_EQ(at(6), at(4));
    EXPECT_THROW(saveWave(samples, folder / "missing/a.wav"), std::runtime_error);
}

}  // namespace
}  // namespace marble
