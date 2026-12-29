// Pictures in memory: from files, from formulas, and to PNG files.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "lanthorn/error.h"

namespace lanthorn {

constexpr int kLargestPicture = 16384;  // pixels per side

// The numbers behind the names are the bits of a channel. 16-bit channels have the byte order of this machine.
enum class PixelFormat { grey8, grey_alpha8, rgb8, rgba8, grey16, grey_alpha16, rgb16, rgba16, dxt1, dxt3, dxt5 };
const char* name_of(PixelFormat format);
bool compressed(PixelFormat format);
int channels(PixelFormat format);  // 1 to 4; compressed pictures have 4
// Bytes of a picture of this size without further levels.
std::uint64_t byte_size(PixelFormat format, int width, int height);

struct Picture {
  struct Level {
    int width;
    int height;
    std::size_t offset;  // in bytes
    std::size_t size;
  };

  Picture() = default;
  // One level, all bytes 0. Throws Error for sizes below 1 or above the limit.
  Picture(int width, int height, PixelFormat format = PixelFormat::rgba8);

  int width() const { return levels.empty() ? 0 : levels[0].width; }
  int height() const { return levels.empty() ? 0 : levels[0].height; }
  std::uint8_t* pixel(int x, int y);  // of the first level, not compressed
  const std::uint8_t* pixel(int x, int y) const;

  PixelFormat format = PixelFormat::rgba8;
  std::vector<Level> levels;  // the largest first, rows from top to bottom
  std::vector<std::uint8_t> bytes;
};

// Reads PNG, DDS or KTX; the first bytes tell which. Throws FileError; `name` begins the message.
Picture read_picture(std::string_view file, const std::string& name);
// A PNG file with the first level. Compressed pictures are unpacked. `effort` goes from 0 (fast) to 9 (small).
std::string write_png(const Picture& picture, int effort = 6);

// The same picture with 8 bits for red, green, blue and alpha. Grey becomes equal parts of red, green and blue.
Picture to_rgba8(const Picture& picture);
// Adds all smaller levels down to 1 x 1, or returns the picture as it is if it has several levels. Each level has half the size of
// the one before, rounded down, and each of its pixels is the mean of the area that it covers. Compressed pictures are unpacked.
Picture with_levels(const Picture& picture);
// A normal map from the brightness of a picture, which is taken as height. The picture repeats at its edges.
Picture normals_of(const Picture& heights, float strength);

// Pictures made of formulas. They repeat without a seam, and the same values give the same picture everywhere.
struct Pattern {
  std::string kind = "checker";  // one of pattern_kinds()
  int size = 256;                // pixels per side, 1 to 2048
  std::uint32_t seed = 1;
  friend bool operator==(const Pattern& a, const Pattern& b) { return a.kind == b.kind && a.size == b.size && a.seed == b.seed; }
};
const std::vector<std::string>& pattern_kinds();
Picture make_pattern(const Pattern& pattern);          // colours
Picture make_pattern_normals(const Pattern& pattern);  // the normal map that belongs to it

}  // namespace lanthorn
