#pragma once

#include "interface.h"

#include <cstdint>
#include <vector>

namespace snake {

constexpr unsigned tone_rate = 22050; // samples per second

/// The sounds are calculated, one channel with 16 bits.
std::vector<std::int16_t> tone(Sound sound);

} // namespace snake
