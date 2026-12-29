#include "blocks.h"

#include <algorithm>
#include <array>

namespace lanthorn {
namespace {

using Pixel = std::array<std::uint8_t, 4>;

Pixel from_565(unsigned value) {
  const unsigned r = value >> 11U & 31U;
  const unsigned g = value >> 5U & 63U;
  const unsigned b = value & 31U;
  return {static_cast<std::uint8_t>((r * 255 + 15) / 31), static_cast<std::uint8_t>((g * 255 + 31) / 63), static_cast<std::uint8_t>((b * 255 + 15) / 31), 255};
}

// Eight bytes of colour: two end points and 2 bits for each of the 16 pixels. Only DXT1 has a mode with a transparent entry.
void colours(const std::uint8_t* block, bool may_be_transparent, std::array<Pixel, 16>& out) {
  const unsigned first = block[0] | static_cast<unsigned>(block[1]) << 8U;
  const unsigned second = block[2] | static_cast<unsigned>(block[3]) << 8U;
  std::array<Pixel, 4> table{from_565(first), from_565(second), Pixel{}, Pixel{}};
  const bool four = first > second || !may_be_transparent;
  for (std::size_t c = 0; c < 3; ++c) {
    const unsigned a = table[0][c];
    const unsigned b = table[1][c];
    table[2][c] = static_cast<std::uint8_t>(four ? (2 * a + b + 1) / 3 : (a + b) / 2);
    table[3][c] = static_cast<std::uint8_t>(four ? (a + 2 * b + 1) / 3 : 0);
  }
  table[2][3] = 255;
  table[3][3] = four ? 255 : 0;
  for (std::size_t i = 0; i < 16; ++i) out[i] = table[block[4 + i / 4] >> (i % 4 * 2) & 3U];
}

// Eight bytes of alpha: two end points and 3 bits for each pixel.
void smooth_alpha(const std::uint8_t* block, std::array<Pixel, 16>& out) {
  const unsigned a = block[0];
  const unsigned b = block[1];
  std::array<std::uint8_t, 8> table{block[0], block[1]};
  if (a > b) {
    for (unsigned i = 1; i < 7; ++i) table[i + 1] = static_cast<std::uint8_t>(((7 - i) * a + i * b + 3) / 7);
  } else {
    for (unsigned i = 1; i < 5; ++i) table[i + 1] = static_cast<std::uint8_t>(((5 - i) * a + i * b + 2) / 5);
    table[6] = 0;
    table[7] = 255;
  }
  std::uint64_t bits = 0;
  for (std::size_t i = 0; i < 6; ++i) bits |= std::uint64_t{block[2 + i]} << (8 * i);
  for (std::size_t i = 0; i < 16; ++i) out[i][3] = table[bits >> (3 * i) & 7U];
}

}  // namespace

void unpack_blocks(PixelFormat format, const std::uint8_t* from, int width, int height, std::uint8_t* to) {
  std::array<Pixel, 16> pixels;
  for (int top = 0; top < height; top += 4) {
    for (int left = 0; left < width; left += 4) {
      if (format == PixelFormat::dxt1) {
        colours(from, true, pixels);
        from += 8;
      } else {
        colours(from + 8, false, pixels);
        if (format == PixelFormat::dxt3) {
          for (std::size_t i = 0; i < 16; ++i) pixels[i][3] = static_cast<std::uint8_t>((from[i / 2] >> (i % 2 * 4) & 15U) * 17U);
        } else {
          smooth_alpha(from, pixels);
        }
        from += 16;
      }
      for (int y = top; y < std::min(top + 4, height); ++y) {
        for (int x = left; x < std::min(left + 4, width); ++x) {
          const Pixel& pixel = pixels[static_cast<std::size_t>((y - top) * 4 + x - left)];
          std::copy(pixel.begin(), pixel.end(), to + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4);
        }
      }
    }
  }
}

}  // namespace lanthorn
