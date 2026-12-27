// The sounds of the game, calculated from sine waves.
#pragma once

#include <cstdint>
#include <vector>

namespace hangman {

enum class Sound { Right, Wrong, Won, Lost };

constexpr Sound kAllSounds[] = {Sound::Right, Sound::Wrong, Sound::Won, Sound::Lost};
constexpr unsigned kSampleRate = 44100;

// One channel, kSampleRate samples per second.
std::vector<std::int16_t> soundSamples(Sound sound);

} // namespace hangman
