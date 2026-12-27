// The three sounds of the game, calculated, and a mixer that plays them.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pong {

constexpr int kSampleRate = 48000;

enum class Tone { Paddle, Wall, Point };
constexpr std::size_t kToneCount = 3;

std::vector<std::int16_t> makeTone(Tone tone);

// Several tones may sound at the same time. The caller has to make sure that start() and mix() do not run at once.
class Mixer {
public:
    Mixer();

    // A tone that is still sounding begins again.
    void start(Tone tone);

    void mix(std::int16_t* samples, std::size_t count);

private:
    struct Voice {
        std::vector<std::int16_t> samples;
        std::size_t next = 0;
    };
    std::array<Voice, kToneCount> voices_;
};

} // namespace pong
