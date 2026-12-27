#include "sound.h"

#include <algorithm>
#include <cmath>

namespace hangman {
namespace {

struct Note {
    double hertz;
    double start;  // seconds
    double length;
    double loudness; // 0 to 1, the sum of all notes that sound together stays below 1
};

std::vector<Note> notesOf(Sound sound) {
    switch (sound) {
    case Sound::Right:
        return {{660, 0, 0.09, 0.3}};
    case Sound::Wrong:
        return {{165, 0, 0.14, 0.4}};
    case Sound::Won:
        return {{392.0, 0, 0.2, 0.4}, {493.9, 0.14, 0.2, 0.4}, {587.3, 0.28, 0.2, 0.4}, {784.0, 0.42, 0.7, 0.45}};
    case Sound::Lost:
        return {{349.2, 0, 0.28, 0.4}, {293.7, 0.22, 0.28, 0.4}, {246.9, 0.44, 0.28, 0.4}, {174.6, 0.66, 0.7, 0.45}};
    }
    return {};
}

} // namespace

std::vector<std::int16_t> soundSamples(Sound sound) {
    constexpr double kTurn = 6.283185307179586;
    constexpr double kAttack = 0.006;
    const std::vector<Note> notes = notesOf(sound);
    double length = 0;
    for (const Note& note : notes) {
        length = std::max(length, note.start + note.length);
    }
    std::vector<double> mix(static_cast<std::size_t>(length * kSampleRate) + 1, 0.0);
    for (const Note& note : notes) {
        const auto first = static_cast<std::size_t>(note.start * kSampleRate);
        const auto count = static_cast<std::size_t>(note.length * kSampleRate);
        for (std::size_t i = 0; i < count && first + i < mix.size(); ++i) {
            const double t = static_cast<double>(i) / kSampleRate;
            const double left = 1 - t / note.length;
            // A quick start and an end that fades to nothing, otherwise the loudspeaker clicks.
            const double envelope = std::min(1.0, t / kAttack) * left * left;
            const double wave = 0.8 * std::sin(kTurn * note.hertz * t) + 0.2 * std::sin(2 * kTurn * note.hertz * t);
            mix[first + i] += note.loudness * envelope * wave;
        }
    }
    std::vector<std::int16_t> samples;
    samples.reserve(mix.size());
    for (double value : mix) {
        samples.push_back(static_cast<std::int16_t>(std::lround(std::clamp(value, -1.0, 1.0) * 32767)));
    }
    return samples;
}

} // namespace hangman
