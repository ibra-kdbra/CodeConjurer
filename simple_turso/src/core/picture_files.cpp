#include "picture_files.h"

#include <algorithm>

#include "bytes.h"

namespace lanthorn {
namespace {

constexpr std::string_view kPngMark("\x89PNG\r\n\x1a\n", 8);
constexpr std::string_view kDdsMark("DDS ", 4);
constexpr std::string_view kKtxMark("\xABKTX 11\xBB\r\n\x1A\n", 12);

int levels_of(int width, int height) {
  int count = 1;
  for (int side = std::max(width, height); side > 1; side /= 2) ++count;
  return count;
}

void check_size(const ByteReader& reader, std::uint32_t width, std::uint32_t height, std::uint32_t levels) {
  if (width < 1 || height < 1 || width > static_cast<std::uint32_t>(kLargestPicture) || height > static_cast<std::uint32_t>(kLargestPicture)) {
    reader.fail("a picture of " + std::to_string(width) + " x " + std::to_string(height) + " pixels; 1 to " + std::to_string(kLargestPicture) + " are possible");
  }
  if (levels > static_cast<std::uint32_t>(levels_of(static_cast<int>(width), static_cast<int>(height)))) {
    reader.fail(std::to_string(levels) + " levels are too many for a picture of this size");
  }
}

void add_level(Picture& picture, ByteReader& reader, int width, int height) {
  const std::uint64_t size = byte_size(picture.format, width, height);
  const std::string_view raw = reader.take(size);
  picture.levels.push_back({width, height, picture.bytes.size(), static_cast<std::size_t>(size)});
  picture.bytes.insert(picture.bytes.end(), raw.begin(), raw.end());
}

}  // namespace

// The layout is described in "DDS_HEADER structure" of the DirectX documentation.
Picture read_dds(std::string_view file, const std::string& name) {
  ByteReader reader(file, name);
  reader.take(4);
  if (reader.u32() != 124) reader.fail("damaged DDS header");
  const std::uint32_t flags = reader.u32();
  const std::uint32_t height = reader.u32();
  const std::uint32_t width = reader.u32();
  const std::uint32_t pitch = reader.u32();
  reader.u32();  // depth
  const std::uint32_t level_field = reader.u32();
  reader.take(44);
  if (reader.u32() != 32) reader.fail("damaged DDS header");
  const std::uint32_t kind = reader.u32();
  const std::string_view code = reader.take(4);
  const std::uint32_t bits = reader.u32();
  std::uint32_t masks[4];
  for (std::uint32_t& mask : masks) mask = reader.u32();
  reader.u32();
  const std::uint32_t extras = reader.u32();
  reader.take(12);
  if ((extras & 0x200U) != 0) reader.fail("cube maps are not supported");
  if ((extras & 0x200000U) != 0) reader.fail("volume pictures are not supported");
  const std::uint32_t levels = (flags & 0x20000U) != 0 ? std::max(1U, level_field) : 1U;
  check_size(reader, width, height, levels);

  Picture result;
  const auto w = static_cast<int>(width);
  const auto h = static_cast<int>(height);
  if ((kind & 4U) != 0) {
    if (code == "DXT1") {
      result.format = PixelFormat::dxt1;
    } else if (code == "DXT3") {
      result.format = PixelFormat::dxt3;
    } else if (code == "DXT5") {
      result.format = PixelFormat::dxt5;
    } else if (code == "DX10") {
      reader.fail("DDS files with the header DX10 are not supported");
    } else {
      reader.fail("a DDS file with an unknown kind of pixels");
    }
    for (std::uint32_t i = 0; i < levels; ++i) add_level(result, reader, std::max(1, w >> i), std::max(1, h >> i));
    return result;
  }
  const bool with_alpha = (kind & 1U) != 0;
  const auto shift_of = [&](std::uint32_t mask) {
    for (std::uint32_t shift = 0; shift < 32; shift += 8) {
      if (mask == 0xFFU << shift) return shift;
    }
    reader.fail("a DDS file with an unknown kind of pixels");
  };
  if ((kind & 0x40U) == 0 || (bits != 32 && bits != 24) || (bits == 24 && with_alpha)) reader.fail("a DDS file with an unknown kind of pixels");
  const std::uint32_t shifts[4] = {shift_of(masks[0]), shift_of(masks[1]), shift_of(masks[2]), with_alpha ? shift_of(masks[3]) : 0};
  const std::uint32_t pixel = bits / 8;
  if (std::max({shifts[0], shifts[1], shifts[2]}) >= bits) reader.fail("a DDS file with an unknown kind of pixels");
  // Some writers fill the rows of the first level up; the header tells their length.
  const std::uint32_t first_row = (flags & 8U) != 0 && pitch > width * pixel && pitch < width * pixel + 64 ? pitch : width * pixel;
  result.format = PixelFormat::rgba8;
  for (std::uint32_t i = 0; i < levels; ++i) {
    const int level_width = std::max(1, w >> i);
    const int level_height = std::max(1, h >> i);
    const std::uint32_t row = i == 0 ? first_row : static_cast<std::uint32_t>(level_width) * pixel;
    const std::string_view raw = reader.take(std::uint64_t{row} * static_cast<std::uint32_t>(level_height));
    const auto size = static_cast<std::size_t>(byte_size(result.format, level_width, level_height));
    result.levels.push_back({level_width, level_height, result.bytes.size(), size});
    result.bytes.reserve(result.bytes.size() + size);
    for (int y = 0; y < level_height; ++y) {
      const char* from = raw.data() + std::size_t{row} * static_cast<std::size_t>(y);
      for (int x = 0; x < level_width; ++x, from += pixel) {
        for (std::size_t c = 0; c < 3; ++c) result.bytes.push_back(static_cast<std::uint8_t>(from[shifts[c] / 8]));
        result.bytes.push_back(with_alpha ? static_cast<std::uint8_t>(from[shifts[3] / 8]) : 255);
      }
    }
  }
  return result;
}

// The layout is described in the "KTX File Format Specification", version 1, of the Khronos Group.
Picture read_ktx(std::string_view file, const std::string& name) {
  ByteReader reader(file, name);
  reader.take(12);
  const std::uint32_t order = reader.u32();
  if (order == 0x01020304U) reader.fail("KTX files with the largest byte first are not supported");
  if (order != 0x04030201U) reader.fail("damaged KTX header");
  const std::uint32_t type = reader.u32();
  reader.u32();  // size of the numbers, 1 for all supported formats
  const std::uint32_t pixels = reader.u32();
  const std::uint32_t internal = reader.u32();
  reader.u32();
  const std::uint32_t width = reader.u32();
  const std::uint32_t height = reader.u32();
  const std::uint32_t depth = reader.u32();
  const std::uint32_t elements = reader.u32();
  const std::uint32_t faces = reader.u32();
  const std::uint32_t levels = std::max(1U, reader.u32());
  const std::uint32_t notes = reader.u32();
  if (faces == 6) reader.fail("cube maps are not supported");
  if (depth != 0) reader.fail("volume pictures are not supported");
  if (elements != 0) reader.fail("arrays of pictures are not supported");
  if (height == 0) reader.fail("pictures without a height are not supported");
  if (faces != 1) reader.fail("damaged KTX header");
  check_size(reader, width, height, levels);

  Picture result;
  switch (internal) {
    case 0x83F0:  // RGB, the transparent entry counts as black
    case 0x83F1: result.format = PixelFormat::dxt1; break;
    case 0x83F2: result.format = PixelFormat::dxt3; break;
    case 0x83F3: result.format = PixelFormat::dxt5; break;
    case 0x8058:
    case 0x1908: result.format = PixelFormat::rgba8; break;
    default: reader.fail("a KTX file with an unknown kind of pixels");
  }
  if (compressed(result.format) ? type != 0 : type != 0x1401 || pixels != 0x1908) reader.fail("a KTX file with an unknown kind of pixels");
  reader.take(notes);
  for (std::uint32_t i = 0; i < levels; ++i) {
    const int level_width = std::max(1, static_cast<int>(width >> i));
    const int level_height = std::max(1, static_cast<int>(height >> i));
    const std::uint32_t size = reader.u32();
    if (size != byte_size(result.format, level_width, level_height)) reader.fail("level " + std::to_string(i) + " has a wrong size");
    add_level(result, reader, level_width, level_height);
  }
  if (internal == 0x83F0) {
    // Without alpha, every pixel is opaque; blocks cannot say so, so they are unpacked.
    result = to_rgba8(result);
    for (std::size_t i = 3; i < result.bytes.size(); i += 4) result.bytes[i] = 255;
  }
  return result;
}

Picture read_picture(std::string_view file, const std::string& name) {
  const auto starts = [&](std::string_view mark) { return file.substr(0, mark.size()) == mark; };
  if (starts(kPngMark)) return read_png(file, name);
  if (starts(kDdsMark)) return read_dds(file, name);
  if (starts(kKtxMark)) return read_ktx(file, name);
  throw FileError(name + ": is no PNG, DDS or KTX picture");
}

}  // namespace lanthorn
