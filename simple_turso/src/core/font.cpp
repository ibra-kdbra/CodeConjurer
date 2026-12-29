#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>

#include "lanthorn/text.h"

namespace lanthorn {
namespace {

// Seven rows of five pixels; the highest bit of a row is its left pixel.
struct Glyph {
  char letter;
  std::array<std::uint8_t, 7> rows;
};
constexpr Glyph kGlyphs[] = {
    {'A', {14,17,17,31,17,17,17}},
    {'B', {30,17,30,17,17,17,30}},
    {'C', {14,17,16,16,16,17,14}},
    {'D', {28,18,17,17,17,18,28}},
    {'E', {31,16,16,30,16,16,31}},
    {'F', {31,16,16,30,16,16,16}},
    {'G', {14,17,16,19,17,17,14}},
    {'H', {17,17,17,31,17,17,17}},
    {'I', {14,4,4,4,4,4,14}},
    {'J', {7,2,2,2,2,18,12}},
    {'K', {17,18,20,24,20,18,17}},
    {'L', {16,16,16,16,16,16,31}},
    {'M', {17,27,21,21,17,17,17}},
    {'N', {17,25,21,19,17,17,17}},
    {'O', {14,17,17,17,17,17,14}},
    {'P', {30,17,17,30,16,16,16}},
    {'Q', {14,17,17,17,21,18,13}},
    {'R', {30,17,17,30,20,18,17}},
    {'S', {15,16,16,14,1,1,30}},
    {'T', {31,4,4,4,4,4,4}},
    {'U', {17,17,17,17,17,17,14}},
    {'V', {17,17,17,17,17,10,4}},
    {'W', {17,17,17,21,21,27,17}},
    {'X', {17,17,10,4,10,17,17}},
    {'Y', {17,17,10,4,4,4,4}},
    {'Z', {31,1,2,4,8,16,31}},
    {'0', {14,19,21,21,21,25,14}},
    {'1', {4,12,4,4,4,4,14}},
    {'2', {14,17,1,6,8,16,31}},
    {'3', {30,1,1,14,1,1,30}},
    {'4', {2,6,10,18,31,2,2}},
    {'5', {31,16,30,1,1,17,14}},
    {'6', {6,8,16,30,17,17,14}},
    {'7', {31,1,2,4,8,8,8}},
    {'8', {14,17,17,14,17,17,14}},
    {'9', {14,17,17,15,1,2,12}},
    {'.', {0,0,0,0,0,12,12}},
    {',', {0,0,0,0,12,4,8}},
    {':', {0,12,12,0,12,12,0}},
    {'-', {0,0,0,31,0,0,0}},
    {'+', {0,4,4,31,4,4,0}},
    {'/', {0,1,2,4,8,16,0}},
    {'(', {2,4,8,8,8,4,2}},
    {')', {8,4,2,2,2,4,8}},
    {'%', {25,26,2,4,8,11,19}},
    {'=', {0,0,31,0,31,0,0}},
    {'_', {0,0,0,0,0,0,31}},
    {'?', {14,17,1,6,4,0,4}},
};

}  // namespace

Picture text_picture(const std::vector<std::string>& lines, int scale) {
  scale = std::clamp(scale, 1, 8);
  std::size_t longest = 1;
  for (const std::string& line : lines) longest = std::max(longest, std::min<std::size_t>(line.size(), 200));
  const int rows = static_cast<int>(std::clamp<std::size_t>(lines.size(), 1, 100));
  Picture picture((static_cast<int>(longest) * 6 + 3) * scale, (rows * 9 + 2) * scale);
  for (std::size_t i = 3; i < picture.bytes.size(); i += 4) picture.bytes[i] = 150;
  for (std::size_t l = 0; l < lines.size() && l < 100; ++l) {
    for (std::size_t c = 0; c < lines[l].size() && c < longest; ++c) {
      if (lines[l][c] == ' ') continue;
      const char wanted = static_cast<char>(std::toupper(static_cast<unsigned char>(lines[l][c])));
      const Glyph* glyph = std::find_if(std::begin(kGlyphs), std::end(kGlyphs), [&](const Glyph& g) { return g.letter == wanted; });
      if (glyph == std::end(kGlyphs)) glyph = std::find_if(std::begin(kGlyphs), std::end(kGlyphs), [](const Glyph& g) { return g.letter == '?'; });
      for (int y = 0; y < 7 * scale; ++y) {
        for (int x = 0; x < 5 * scale; ++x) {
          if ((glyph->rows[static_cast<std::size_t>(y / scale)] >> (4 - x / scale) & 1U) == 0) continue;
          std::uint8_t* pixel = picture.pixel((2 + static_cast<int>(c) * 6) * scale + x, (2 + static_cast<int>(l) * 9) * scale + y);
          pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
        }
      }
    }
  }
  return picture;
}

}  // namespace lanthorn
