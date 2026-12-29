#include "core/sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "core/turns.hpp"

namespace marble {
namespace {

// A small generator with the same results everywhere.
class Noise {
public:
    explicit Noise(std::uint32_t seed) : state_(seed) {}
    double next() {  // 0 to 1
        state_ = state_ * 1664525u + 1013904223u;
        return (state_ >> 8) / 16777216.0;
    }
    int below(int n) { return static_cast<int>(next() * n); }

private:
    std::uint32_t state_;
};

double wave(double turns) { return std::sin(2.0 * pi * (turns - std::floor(turns))); }

// Sums up partial tones that start together and fade with different speeds.
struct Partial {
    double frequency;
    double loudness;
    double halfLife;  // seconds
};

std::vector<float> struck(const std::vector<Partial>& partials, double seconds, double attack, double glide = 0) {
    std::vector<float> samples(static_cast<std::size_t>(seconds * sampleRate));
    for (const Partial& partial : partials) {
        double phase = 0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double t = static_cast<double>(i) / sampleRate;
            const double rise = std::min(t / attack, 1.0);
            samples[i] += static_cast<float>(partial.loudness * rise * std::exp2(-t / partial.halfLife) * wave(phase));
            phase += partial.frequency * std::exp2(glide * t) / sampleRate;
        }
    }
    // The end fades out, so that it does not click.
    const std::size_t tail = std::min<std::size_t>(samples.size(), sampleRate / 100);
    for (std::size_t i = 0; i < tail; ++i) {
        samples[samples.size() - 1 - i] *= static_cast<float>(i) / static_cast<float>(tail);
    }
    return samples;
}

void addAt(std::vector<float>& to, const std::vector<float>& what, double seconds, float loudness) {
    const auto start = static_cast<std::size_t>(seconds * sampleRate);
    to.resize(std::max(to.size(), start + what.size()));
    for (std::size_t i = 0; i < what.size(); ++i) {
        to[start + i] += what[i] * loudness;
    }
}

// Glass on stone: a short knock of noise and a few tones that do not fit together.
std::vector<float> knock(double height, double noise, double seconds) {
    std::vector<float> samples = struck({{height, 0.5, 0.030}, {height * 2.76, 0.28, 0.018}, {height * 5.4, 0.14, 0.010}},
                                        seconds, 0.0008);
    Noise dice(77);
    double low = 0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        low += 0.35 * (dice.next() * 2 - 1 - low);
        const double t = static_cast<double>(i) / sampleRate;
        samples[i] += static_cast<float>(noise * low * std::min(t / 0.0004, 1.0) * std::exp2(-t / 0.006));
    }
    // Leaves some room below the loudest number.
    float peak = 0;
    for (const float sample : samples) peak = std::max(peak, std::abs(sample));
    for (float& sample : samples) sample *= std::min(0.9f / peak, 1.0f);
    return samples;
}

double tone(int halfTones) { return 220.0 * std::exp2(halfTones / 12.0); }  // 0 = A below middle C

struct Style {
    std::uint32_t seed;
    int root;                       // half tones from A
    std::array<int, 5> scale;       // five tones of an octave
    std::array<int, 8> chords;      // steps of the scale, one for each part
    double beat;                    // seconds
    double density;                 // how often a bell is struck
};

constexpr Style styles[tuneCount] = {
    {11, 0, {0, 3, 5, 7, 10}, {0, 3, 2, 4, 0, 1, 3, 2}, 0.62, 0.55},
    {29, 5, {0, 2, 4, 7, 9}, {0, 4, 1, 3, 0, 2, 4, 3}, 0.55, 0.62},
    {53, -4, {0, 2, 5, 7, 9}, {0, 2, 3, 1, 4, 2, 3, 0}, 0.74, 0.48},
    {83, 2, {0, 3, 5, 8, 10}, {0, 1, 4, 3, 2, 1, 3, 4}, 0.50, 0.68},
};

Tune compose(const Style& style) {
    constexpr int beatsInPart = 8;
    constexpr int parts = 24;
    Noise dice(style.seed);
    Tune tune;
    const auto samples = [&](double beats) { return static_cast<std::int64_t>(beats * style.beat * sampleRate); };
    const auto pitch = [&](int step) {
        const int octave = step >= 0 ? step / 5 : -((4 - step) / 5);
        return static_cast<float>(tone(style.root + 12 * octave + style.scale[static_cast<std::size_t>(step - octave * 5)]));
    };
    int melody = 5;
    for (int part = 0; part < parts; ++part) {
        const int chord = style.chords[static_cast<std::size_t>(part % 8)];
        const double start = part * beatsInPart;
        const auto hold = static_cast<std::int32_t>(samples(beatsInPart * 0.9));
        for (const int step : {chord, chord + 2, chord + 4}) {
            tune.notes.push_back({samples(start), hold, pitch(step), 0.050f, Tune::Note::Voice::pad});
        }
        tune.notes.push_back({samples(start), static_cast<std::int32_t>(samples(3)), pitch(chord - 5), 0.11f, Tune::Note::Voice::bass});
        tune.notes.push_back({samples(start + 4), static_cast<std::int32_t>(samples(3)), pitch(chord - 5), 0.08f, Tune::Note::Voice::bass});
        // The melody walks up and down in small steps and rests in every fourth part.
        for (int half = 0; half < beatsInPart * 2 && part % 4 != 3; ++half) {
            if (dice.next() > style.density) continue;
            melody = std::clamp(melody + dice.below(5) - 2, 3, 12);
            const float loud = static_cast<float>(0.045 + 0.035 * dice.next()) * (half % 4 == 0 ? 1.3f : 1.0f);
            tune.notes.push_back({samples(start + half * 0.5), static_cast<std::int32_t>(samples(0.5)), pitch(melody), loud,
                                  Tune::Note::Voice::bell});
        }
    }
    std::stable_sort(tune.notes.begin(), tune.notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    tune.length = samples(parts * beatsInPart);
    return tune;
}

}  // namespace

Sound bounceSound(double hit) {
    return hit < 8 ? Sound::bounceSoft : hit < 20 ? Sound::bounceMiddle : Sound::bounceHard;
}

std::vector<float> makeSound(Sound sound) {
    switch (sound) {
        case Sound::hover: return struck({{990, 0.16, 0.02}, {1980, 0.04, 0.01}}, 0.09, 0.002);
        case Sound::click: return struck({{660, 0.3, 0.03}, {1320, 0.12, 0.02}}, 0.16, 0.001, 2.0);
        case Sound::count: return struck({{440, 0.4, 0.09}, {880, 0.12, 0.05}, {1320, 0.05, 0.03}}, 0.45, 0.004);
        case Sound::go: return struck({{880, 0.35, 0.18}, {1320, 0.16, 0.12}, {1760, 0.10, 0.08}}, 0.9, 0.004);
        case Sound::bounceSoft: return knock(1150, 0.25, 0.14);
        case Sound::bounceMiddle: return knock(880, 0.5, 0.2);
        case Sound::bounceHard: return knock(620, 0.8, 0.28);
        case Sound::goal: {
            std::vector<float> samples;
            int i = 0;
            for (const int step : {3, 7, 10, 15, 19}) {
                const double f = tone(step + 12);
                addAt(samples, struck({{f, 0.24, 0.35}, {f * 2, 0.10, 0.2}, {f * 3, 0.04, 0.1}}, 1.4, 0.004), 0.11 * i++, 1);
            }
            return samples;
        }
        case Sound::fall: return struck({{520, 0.3, 0.3}, {780, 0.1, 0.2}}, 0.8, 0.01, -2.2);
        case Sound::crushed: {
            std::vector<float> samples = knock(240, 0.9, 0.4);
            addAt(samples, knock(330, 0.6, 0.3), 0.07, 0.6f);
            return samples;
        }
        case Sound::unlock: {
            std::vector<float> samples;
            addAt(samples, struck({{tone(22), 0.25, 0.15}, {tone(34), 0.08, 0.1}}, 0.6, 0.004), 0, 1);
            addAt(samples, struck({{tone(29), 0.25, 0.25}, {tone(41), 0.08, 0.1}}, 0.9, 0.004), 0.14, 1);
            return samples;
        }
    }
    return {};
}

const Tune& tune(int index) {
    static const std::array<Tune, tuneCount> all = [] {
        std::array<Tune, tuneCount> made;
        for (std::size_t i = 0; i < made.size(); ++i) made[i] = compose(styles[i]);
        return made;
    }();
    return all[static_cast<std::size_t>(std::clamp(index, 0, tuneCount - 1))];
}

Mixer::Mixer() {
    for (std::size_t i = 0; i < soundCount; ++i) {
        sounds_[i] = makeSound(static_cast<Sound>(i));
    }
    tune(0);  // composes all of them now and not in the thread of the sound device
}

bool Mixer::order(const Order& order) {
    const std::size_t written = written_.load(std::memory_order_relaxed);
    if (written - read_.load(std::memory_order_acquire) >= ringSize) {
        return false;  // nobody listens: there is no device
    }
    ring_[written % ringSize] = order;
    written_.store(written + 1, std::memory_order_release);
    return true;
}

void Mixer::play(Sound sound, double loudness) {
    order({Order::Kind::sound, static_cast<std::uint8_t>(sound), static_cast<float>(std::clamp(loudness, 0.0, 1.0))});
}

void Mixer::music(int tuneIndex) {
    if (tuneIndex != wantedTune_ &&
        order({Order::Kind::tune, static_cast<std::uint8_t>(std::clamp(tuneIndex, -1, tuneCount - 1) + 1), 1})) {
        wantedTune_ = tuneIndex;
    }
}

void Mixer::volumes(int musicPercent, int soundsPercent) {
    // Loudness is heard in proportions; the square makes the steps of the slider look even.
    const auto volume = [](int percent) {
        const float part = static_cast<float>(std::clamp(percent, 0, 100)) / 100.0f;
        return part * part;
    };
    musicVolume_ = volume(musicPercent);
    soundVolume_ = volume(soundsPercent);
}

void Mixer::quietMusic(bool quiet) { quiet_ = quiet; }

void Mixer::bounce(double hit, std::int64_t step) {
    if (step < lastBounce_) {
        lastBounce_ = step - stepsBetweenBounces;  // a new run
    }
    if (!(hit >= quietestBounce) || step - lastBounce_ < stepsBetweenBounces) {
        return;
    }
    lastBounce_ = step;
    play(bounceSound(hit), std::min(0.25 + hit / 40.0, 1.0));
}

void Mixer::obey(const Order& order) {
    if (order.kind == Order::Kind::tune) {
        nextTune_ = order.which == 0 ? nullptr : &tune(order.which - 1);
        return;
    }
    // A free place, or else the one that is nearest to its end.
    Playing* place = &playing_[0];
    std::size_t least = SIZE_MAX;
    for (Playing& candidate : playing_) {
        const std::size_t rest = candidate.samples == nullptr ? 0 : candidate.samples->size() - candidate.next;
        if (rest < least) {
            least = rest;
            place = &candidate;
        }
    }
    *place = {&sounds_[order.which], 0, order.loudness};
}

float Mixer::musicSample() {
    // Changes of the tune fade out and in.
    if (tune_ != nextTune_) {
        tuneLevel_ -= 1.0 / (0.7 * sampleRate);
        if (tuneLevel_ <= 0 || tune_ == nullptr) {
            tune_ = nextTune_;
            tuneLevel_ = 0;
            position_ = 0;
            nextNote_ = 0;
            for (Ringing& ringing : ringing_) ringing.age = -1;
        }
    } else if (tuneLevel_ < 1) {
        tuneLevel_ = std::min(tuneLevel_ + 1.0 / (0.7 * sampleRate), 1.0);
    }
    if (tune_ == nullptr) {
        return 0;
    }

    while (nextNote_ < tune_->notes.size() && tune_->notes[nextNote_].start <= position_) {
        for (Ringing& ringing : ringing_) {
            if (ringing.age < 0) {
                ringing = {tune_->notes[nextNote_], 0, 0, 1};
                break;
            }
        }
        ++nextNote_;
    }
    if (++position_ >= tune_->length) {
        position_ = 0;
        nextNote_ = 0;
    }

    double sum = 0;
    for (Ringing& ringing : ringing_) {
        if (ringing.age < 0) continue;
        const double t = static_cast<double>(ringing.age) / sampleRate;
        double level = 0;
        double shape = 0;
        switch (ringing.note.voice) {
            case Tune::Note::Voice::pad:
                level = std::min(t / 1.2, 1.0);
                shape = wave(ringing.phase) + 0.35 * wave(ringing.phase * 2) + 0.5 * wave(ringing.phase * 1.004);
                break;
            case Tune::Note::Voice::bell:
                level = std::min(t / 0.004, 1.0) * std::exp2(-t / 0.35);
                shape = wave(ringing.phase) + 0.3 * wave(ringing.phase * 3) * std::exp2(-t / 0.08);
                break;
            case Tune::Note::Voice::bass:
                level = std::min(t / 0.03, 1.0) * std::exp2(-t / 0.9);
                shape = wave(ringing.phase) + 0.25 * wave(ringing.phase * 2);
                break;
        }
        ringing.phase += ringing.note.frequency / sampleRate;
        if (++ringing.age > ringing.note.length) {
            ringing.fade *= 1.0 - 6.0 / sampleRate;
        }
        sum += level * shape * ringing.fade * ringing.note.loudness;
        if (ringing.fade < 0.002 || (ringing.note.voice != Tune::Note::Voice::pad && level < 1e-4 && t > 0.1)) {
            ringing.age = -1;
        }
    }
    return static_cast<float>(sum * tuneLevel_);
}

void Mixer::deviceStarts() {
    delivered_ = 0;
    playing_ = {};
    for (std::size_t read = read_.load(); read != written_.load(); ++read) {
        if (ring_[read % ringSize].kind == Order::Kind::tune) obey(ring_[read % ringSize]);
    }
    read_.store(written_.load());
}

void Mixer::fill(float* samples, int frames) {
    if (delivered_ < leadIn) {
        delivered_ += frames;
        std::fill(samples, samples + frames, 0.0f);
        return;
    }
    for (std::size_t read = read_.load(std::memory_order_relaxed); read != written_.load(std::memory_order_acquire);) {
        obey(ring_[read % ringSize]);
        read_.store(++read, std::memory_order_release);
    }
    const float music = musicVolume_ * (quiet_ ? 0.3f : 1.0f);
    const float sounds = soundVolume_;
    for (int i = 0; i < frames; ++i) {
        musicNow_ += (music - musicNow_) * 0.0005f;  // no clicks when a slider moves
        float mixed = 0;
        for (Playing& playing : playing_) {
            if (playing.samples == nullptr) continue;
            mixed += (*playing.samples)[playing.next] * playing.loudness;
            if (++playing.next >= playing.samples->size()) playing.samples = nullptr;
        }
        const float all = mixed * sounds + (musicNow_ > 1e-6f || music > 0 ? musicSample() * musicNow_ : 0.0f);
        // Bends loud places smoothly instead of cutting them off.
        samples[i] = std::tanh(all);
    }
}

void saveWave(const std::vector<float>& samples, const std::string& path) {
    std::vector<std::uint8_t> bytes;
    const auto put = [&](std::uint32_t value, int count) {
        for (int i = 0; i < count; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    const auto word = [&](const char* text) { bytes.insert(bytes.end(), text, text + 4); };
    const auto size = static_cast<std::uint32_t>(samples.size() * 2);
    word("RIFF");
    put(36 + size, 4);
    word("WAVE");
    word("fmt ");
    put(16, 4);
    put(1, 2);  // plain samples
    put(1, 2);  // one channel
    put(sampleRate, 4);
    put(sampleRate * 2, 4);
    put(2, 2);
    put(16, 2);
    word("data");
    put(size, 4);
    for (const float sample : samples) {
        put(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767))), 2);
    }
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        throw std::runtime_error("cannot write '" + path + "'");
    }
    const bool good = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    if (std::fclose(file) != 0 || !good) {
        throw std::runtime_error("cannot write '" + path + "'");
    }
}

}  // namespace marble
