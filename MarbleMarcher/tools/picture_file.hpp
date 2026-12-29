// Writes pictures in the PNG format, without compression.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace marble {

// `pixels`: rows from top to bottom, `channels` bytes for each point (3: colour, 4: colour and opacity).
// Throws std::runtime_error if the file cannot be written.
void savePng(const std::string& path, const std::vector<std::uint8_t>& pixels, int width, int height, int channels);

}  // namespace marble
