// All sounds and the music, calculated. Nothing here knows about sound devices: the mixer fills buffers with samples.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace marble {

inline constexpr int sampleRate = 48000;

enum class Sound {
    hover, click, count, go, bounceSoft, bounceMiddle, bounceHard, goal, fall, crushed, unlock
};
inline constexpr std::size_t soundCount = 11;

// Speed at a right angle to the surface, in marble radii per second, to one of the three bounces.
inline constexpr double quietestBounce = 2.5;
Sound bounceSound(double hit);

// The samples of one sound, between -1 and 1.
std::vector<float> makeSound(Sound sound);

// A piece of music: notes in the order of their beginning. After `length` samples it starts again.
struct Tune {
    struct Note {
        std::int64_t start;    // samples
        std::int32_t length;   // until the string is let go
        float frequency;
        float loudness;
        enum class Voice : std::uint8_t { pad, bell, bass } voice;
    };
    std::vector<Note> notes;
    std::int64_t length = 0;
};
inline constexpr int tuneCount = 4;
const Tune& tune(int index);

// Mixes sounds and music. `fill` belongs to the thread of the sound device, everything else to the thread of the game;
// between them there is a ring of orders without locks.
class Mixer {
public:
    Mixer();

    // --- called by the game
    void play(Sound sound, double loudness = 1);
    void music(int tuneIndex);      // -1: silence; the same tune goes on
    void volumes(int musicPercent, int soundsPercent);
    void quietMusic(bool quiet);    // less loud while the game is paused
    // Bounces are played at most ten times per second, however often the marble trembles.
    void bounce(double hit, std::int64_t step);

    // Before a device starts: forgets sounds that nobody has heard, but not the music that was chosen.
    void deviceStarts();

    // --- called by the sound device: `frames` samples for one channel, all between -1 and 1
    void fill(float* samples, int frames);

    static constexpr int stepsBetweenBounces = 6;
    // Many devices swallow the first moments. Until so many samples have been delivered, sounds wait.
    static constexpr std::int64_t leadIn = sampleRate / 5;

private:
    struct Order {
        enum class Kind : std::uint8_t { sound, tune } kind;
        std::uint8_t which;
        float loudness;
    };
    struct Playing {
        const std::vector<float>* samples = nullptr;
        std::size_t next = 0;
        float loudness = 0;
    };
    struct Ringing {
        Tune::Note note{};
        std::int64_t age = -1;  // -1: free
        double phase = 0;
        double fade = 1;
    };

    bool order(const Order& order);
    void obey(const Order& order);
    float musicSample();

    static constexpr std::size_t ringSize = 64;
    std::array<Order, ringSize> ring_{};
    std::atomic<std::size_t> written_{0};
    std::atomic<std::size_t> read_{0};
    std::atomic<float> musicVolume_{0.6f};
    std::atomic<float> soundVolume_{0.8f};
    std::atomic<bool> quiet_{false};

    // of the game
    std::int64_t lastBounce_ = -stepsBetweenBounces;
    int wantedTune_ = -1;

    // of the sound device
    std::int64_t delivered_ = 0;
    std::array<Playing, 24> playing_{};
    std::array<Ringing, 32> ringing_{};
    const Tune* tune_ = nullptr;
    const Tune* nextTune_ = nullptr;
    std::int64_t position_ = 0;
    std::size_t nextNote_ = 0;
    double tuneLevel_ = 0;
    float musicNow_ = 0;
    std::array<std::vector<float>, soundCount> sounds_;
};

// 16 bit WAV file with one channel. Throws std::runtime_error if it cannot be written.
void saveWave(const std::vector<float>& samples, const std::string& path);

}  // namespace marble
