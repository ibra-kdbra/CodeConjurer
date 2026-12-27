#pragma once

#include <cstdint>
#include <vector>

namespace Chess
{

enum SoundEffect { MoveSound, CaptureSound, CastleSound, CheckSound, StartSound, EndSound, SoundEffectNum };

inline constexpr int sound_rate = 44100; // Samples for each second

/*!
  Compute a sound effect: a single channel of 16 bit samples.

  It starts and ends with silence, so that nothing is heard but the sound itself.
*/
std::vector<int16_t> make_sound(SoundEffect effect);

} // namespace Chess
