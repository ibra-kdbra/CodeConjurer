#include "lanthorn/picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "blocks.h"
#include "lanthorn/math.h"

namespace lanthorn {

const char* name_of(PixelFormat format) {
  switch (format) {
    case PixelFormat::grey8: return "grey, 8 bits";
    case PixelFormat::grey_alpha8: return "grey with alpha, 8 bits";
    case PixelFormat::rgb8: return "RGB, 8 bits";
    case PixelFormat::rgba8: return "RGBA, 8 bits";
    case PixelFormat::grey16: return "grey, 16 bits";
    case PixelFormat::grey_alpha16: return "grey with alpha, 16 bits";
    case PixelFormat::rgb16: return "RGB, 16 bits";
    case PixelFormat::rgba16: return "RGBA, 16 bits";
    case PixelFormat::dxt1: return "DXT1";
    case PixelFormat::dxt3: return "DXT3";
    case PixelFormat::dxt5: return "DXT5";
  }
  return "";
}

bool compressed(PixelFormat format) { return format >= PixelFormat::dxt1; }

int channels(PixelFormat format) { return compressed(format) ? 4 : static_cast<int>(format) % 4 + 1; }

namespace {
bool deep(PixelFormat format) { return format >= PixelFormat::grey16 && !compressed(format); }
std::size_t pixel_size(PixelFormat format) { return static_cast<std::size_t>(channels(format)) * (deep(format) ? 2 : 1); }
}  // namespace

std::uint64_t byte_size(PixelFormat format, int width, int height) {
  const auto w = static_cast<std::uint64_t>(width);
  const auto h = static_cast<std::uint64_t>(height);
  if (compressed(format)) return (w + 3) / 4 * ((h + 3) / 4) * (format == PixelFormat::dxt1 ? 8 : 16);
  return w * h * pixel_size(format);
}

Picture::Picture(int width, int height, PixelFormat pixel_format) : format(pixel_format) {
  if (width < 1 || height < 1 || width > kLargestPicture || height > kLargestPicture) {
    throw Error("a picture cannot have " + std::to_string(width) + " x " + std::to_string(height) + " pixels");
  }
  const auto size = static_cast<std::size_t>(byte_size(format, width, height));
  levels.push_back({width, height, 0, size});
  bytes.resize(size);
}

const std::uint8_t* Picture::pixel(int x, int y) const {
  return bytes.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width()) + static_cast<std::size_t>(x)) * pixel_size(format);
}
std::uint8_t* Picture::pixel(int x, int y) { return const_cast<std::uint8_t*>(static_cast<const Picture*>(this)->pixel(x, y)); }

Picture to_rgba8(const Picture& picture) {
  if (picture.format == PixelFormat::rgba8) return picture;
  Picture result;
  result.format = PixelFormat::rgba8;
  std::size_t total = 0;
  for (const Picture::Level& level : picture.levels) {
    const auto size = static_cast<std::size_t>(byte_size(PixelFormat::rgba8, level.width, level.height));
    result.levels.push_back({level.width, level.height, total, size});
    total += size;
  }
  result.bytes.resize(total);
  const int count = channels(picture.format);
  const bool two_bytes = deep(picture.format);
  for (std::size_t i = 0; i < picture.levels.size(); ++i) {
    const Picture::Level& level = picture.levels[i];
    const std::uint8_t* from = picture.bytes.data() + level.offset;
    std::uint8_t* to = result.bytes.data() + result.levels[i].offset;
    if (compressed(picture.format)) {
      unpack_blocks(picture.format, from, level.width, level.height, to);
      continue;
    }
    const std::size_t pixels = static_cast<std::size_t>(level.width) * static_cast<std::size_t>(level.height);
    for (std::size_t p = 0; p < pixels; ++p, to += 4) {
      std::array<std::uint8_t, 4> value{0, 0, 0, 255};
      for (int c = 0; c < count; ++c) {
        if (two_bytes) {
          std::uint16_t wide = 0;
          std::memcpy(&wide, from, 2);
          from += 2;
          value[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>((wide * 255U + 32767U) / 65535U);
        } else {
          value[static_cast<std::size_t>(c)] = *from++;
        }
      }
      if (count == 2) value[3] = value[1];
      if (count <= 2) value[1] = value[2] = value[0];
      std::copy(value.begin(), value.end(), to);
    }
  }
  return result;
}

Picture with_levels(const Picture& picture) {
  if (picture.levels.size() > 1) return picture;
  Picture result = to_rgba8(picture);
  std::size_t total = result.bytes.size();
  int width = result.width();
  int height = result.height();
  while (width > 1 || height > 1) {
    width = std::max(1, width / 2);
    height = std::max(1, height / 2);
    const auto size = static_cast<std::size_t>(byte_size(PixelFormat::rgba8, width, height));
    result.levels.push_back({width, height, total, size});
    total += size;
  }
  result.bytes.resize(total);
  // Along each side, the pixel i of n covers the pixels from i * m / n to (i + 1) * m / n of the larger level. With an odd m the first
  // and the last of them are only partly covered. `share` counts in parts of 1 / n.
  struct Part {
    int first;
    int count;
    std::array<int, 4> share;
  };
  const auto parts = [](int m, int n) {
    std::vector<Part> list(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
      const std::int64_t begin = std::int64_t{i} * m;
      const std::int64_t end = begin + m;
      Part& part = list[static_cast<std::size_t>(i)];
      part.first = static_cast<int>(begin / n);
      part.count = 0;
      for (std::int64_t k = part.first; k * n < end; ++k) {
        part.share[static_cast<std::size_t>(part.count++)] = static_cast<int>(std::min(end, (k + 1) * n) - std::max(begin, k * n));
      }
    }
    return list;
  };
  for (std::size_t l = 1; l < result.levels.size(); ++l) {
    const Picture::Level& large = result.levels[l - 1];
    const Picture::Level& small = result.levels[l];
    const std::vector<Part> columns = parts(large.width, small.width);
    const std::vector<Part> rows = parts(large.height, small.height);
    const std::uint8_t* const from = result.bytes.data() + large.offset;
    std::uint8_t* to = result.bytes.data() + small.offset;
    const std::uint64_t whole = static_cast<std::uint64_t>(large.width) * static_cast<std::uint64_t>(large.height);
    for (const Part& row : rows) {
      for (const Part& column : columns) {
        std::array<std::uint64_t, 4> sum{};
        for (int y = 0; y < row.count; ++y) {
          const std::uint8_t* pixel = from + (static_cast<std::size_t>(row.first + y) * static_cast<std::size_t>(large.width) + static_cast<std::size_t>(column.first)) * 4;
          for (int x = 0; x < column.count; ++x, pixel += 4) {
            const auto weight = static_cast<std::uint64_t>(row.share[static_cast<std::size_t>(y)]) * static_cast<std::uint64_t>(column.share[static_cast<std::size_t>(x)]);
            for (std::size_t c = 0; c < 4; ++c) sum[c] += weight * pixel[c];
          }
        }
        for (std::size_t c = 0; c < 4; ++c) *to++ = static_cast<std::uint8_t>((sum[c] + whole / 2) / whole);
      }
    }
  }
  return result;
}

Picture normals_of(const Picture& heights, float strength) {
  const Picture source = to_rgba8(heights);
  const int width = source.width();
  const int height = source.height();
  Picture result(width, height, PixelFormat::rgba8);
  const auto at = [&](int x, int y) {
    const std::uint8_t* const p = source.pixel((x + width) % width, (y + height) % height);
    return static_cast<float>(p[0] + p[1] + p[2]) * (1.0F / 765.0F);
  };
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      // Rows go down while the second direction of the map goes up.
      const Vec3 normal = normalize({(at(x - 1, y) - at(x + 1, y)) * strength, (at(x, y + 1) - at(x, y - 1)) * strength, 1.0F}, {0, 0, 1});
      std::uint8_t* const p = result.pixel(x, y);
      p[0] = static_cast<std::uint8_t>(std::lround(normal.x * 127.0F + 128.0F));
      p[1] = static_cast<std::uint8_t>(std::lround(normal.y * 127.0F + 128.0F));
      p[2] = static_cast<std::uint8_t>(std::lround(normal.z * 127.0F + 128.0F));
      p[3] = 255;
    }
  }
  return result;
}

}  // namespace lanthorn
