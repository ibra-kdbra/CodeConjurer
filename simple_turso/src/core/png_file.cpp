#include <png.h>

#include <algorithm>
#include <csetjmp>
#include <cstring>
#include <memory>

#include "lanthorn/picture.h"
#include "picture_files.h"

namespace lanthorn {
namespace {

// libpng reports errors by a jump. Therefore the functions that it can leave this way have no objects with destructors; everything
// that must be freed lives in a structure of the caller.
struct Transfer {
  std::string_view input;
  std::size_t position = 0;
  std::string* output = nullptr;
  char message[200] = "";
};

[[noreturn]] void on_error(png_structp png, png_const_charp text) {
  auto* const transfer = static_cast<Transfer*>(png_get_error_ptr(png));
  std::strncpy(transfer->message, text, sizeof transfer->message - 1);
  png_longjmp(png, 1);
}
void on_warning(png_structp, png_const_charp) {}

void on_read(png_structp png, png_bytep to, png_size_t count) {
  auto* const transfer = static_cast<Transfer*>(png_get_io_ptr(png));
  if (count > transfer->input.size() - transfer->position) png_error(png, "the file is too short");
  std::memcpy(to, transfer->input.data() + transfer->position, count);
  transfer->position += count;
}

// The memory for the text is taken by a function that cannot throw through libpng.
bool append(std::string* text, png_bytep from, png_size_t count) noexcept {
  try {
    text->append(reinterpret_cast<const char*>(from), count);
    return true;
  } catch (const std::bad_alloc&) {
    return false;
  }
}
void on_write(png_structp png, png_bytep from, png_size_t count) {
  if (!append(static_cast<Transfer*>(png_get_io_ptr(png))->output, from, count)) png_error(png, "not enough memory");
}
void on_flush(png_structp) {}

struct Reader {
  Transfer transfer;
  png_structp png = nullptr;
  png_infop info = nullptr;
  ~Reader() { png_destroy_read_struct(&png, &info, nullptr); }
};

struct Header {
  png_uint_32 width;
  png_uint_32 height;
  int depth;
  int colours;
  int passes;
  std::size_t row_size;
};

bool read_header(Reader& reader, Header& header) {
  if (setjmp(png_jmpbuf(reader.png)) != 0) return false;
  png_set_user_limits(reader.png, kLargestPicture, kLargestPicture);
  png_set_read_fn(reader.png, &reader.transfer, on_read);
  png_read_info(reader.png, reader.info);
  int depth = 0;
  int colours = 0;
  png_get_IHDR(reader.png, reader.info, &header.width, &header.height, &depth, &colours, nullptr, nullptr, nullptr);
  png_set_expand(reader.png);  // palettes to RGB, 1 to 4 bits to 8, a transparent colour to alpha
  const std::uint16_t probe = 1;
  if (depth == 16 && reinterpret_cast<const unsigned char*>(&probe)[0] == 1) png_set_swap(reader.png);
  header.passes = png_set_interlace_handling(reader.png);
  png_read_update_info(reader.png, reader.info);
  header.depth = png_get_bit_depth(reader.png, reader.info);
  header.colours = png_get_channels(reader.png, reader.info);
  header.row_size = png_get_rowbytes(reader.png, reader.info);
  return true;
}

bool read_rows(Reader& reader, png_bytep to, std::size_t row_size, png_uint_32 count) {
  if (setjmp(png_jmpbuf(reader.png)) != 0) return false;
  for (png_uint_32 row = 0; row < count; ++row) png_read_row(reader.png, to + row * row_size, nullptr);
  return true;
}

bool read_end(Reader& reader) {
  if (setjmp(png_jmpbuf(reader.png)) != 0) return false;
  png_read_end(reader.png, nullptr);
  return true;
}

struct Writer {
  Transfer transfer;
  png_structp png = nullptr;
  png_infop info = nullptr;
  ~Writer() { png_destroy_write_struct(&png, &info); }
};

bool write_all(Writer& writer, const Picture* picture, int effort) {
  if (setjmp(png_jmpbuf(writer.png)) != 0) return false;
  const int count = channels(picture->format);
  const bool deep = picture->format >= PixelFormat::grey16;
  const int colour_types[] = {PNG_COLOR_TYPE_GRAY, PNG_COLOR_TYPE_GRAY_ALPHA, PNG_COLOR_TYPE_RGB, PNG_COLOR_TYPE_RGB_ALPHA};
  png_set_write_fn(writer.png, &writer.transfer, on_write, on_flush);
  png_set_compression_level(writer.png, effort);
  png_set_user_limits(writer.png, kLargestPicture, kLargestPicture);
  png_set_IHDR(writer.png, writer.info, static_cast<png_uint_32>(picture->width()), static_cast<png_uint_32>(picture->height()), deep ? 16 : 8,
               colour_types[count - 1], PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_write_info(writer.png, writer.info);
  const std::uint16_t probe = 1;
  if (deep && reinterpret_cast<const unsigned char*>(&probe)[0] == 1) png_set_swap(writer.png);
  for (int y = 0; y < picture->height(); ++y) png_write_row(writer.png, picture->pixel(0, y));
  png_write_end(writer.png, nullptr);
  return true;
}

}  // namespace

Picture read_png(std::string_view file, const std::string& name) {
  Reader reader;
  reader.transfer.input = file;
  const auto fail = [&](const std::string& text) { throw FileError(name + ": " + text); };
  reader.png = png_create_read_struct(PNG_LIBPNG_VER_STRING, &reader.transfer, on_error, on_warning);
  if (reader.png != nullptr) reader.info = png_create_info_struct(reader.png);
  if (reader.info == nullptr) fail("not enough memory to read a PNG file");
  Header header{};
  if (!read_header(reader, header)) fail(std::string("damaged PNG file: ") + reader.transfer.message);

  Picture result;
  result.format = static_cast<PixelFormat>((header.depth == 16 ? 4 : 0) + header.colours - 1);
  const std::uint64_t size = std::uint64_t{header.row_size} * header.height;
  const auto rows = [&](std::size_t first, png_uint_32 count) {
    if (!read_rows(reader, result.bytes.data() + first * header.row_size, header.row_size, count)) {
      fail(std::string("damaged PNG file: ") + reader.transfer.message);
    }
  };
  if (header.passes > 1) {
    // An interlaced picture needs all rows from the start. No compression of this kind saves more than a factor of 1032.
    if (size / 1032 > file.size()) fail("the file is too short for a picture of " + std::to_string(header.width) + " x " + std::to_string(header.height));
    result.bytes.resize(static_cast<std::size_t>(size));
    for (int pass = 0; pass < header.passes; ++pass) rows(0, header.height);
  } else {
    // Memory grows with the rows that are really there, whatever size the header claims.
    const auto step = static_cast<png_uint_32>(std::max<std::size_t>(1, (std::size_t{1} << 20U) / header.row_size));
    for (png_uint_32 y = 0; y < header.height; y += step) {
      const png_uint_32 count = std::min(step, header.height - y);
      result.bytes.resize((std::size_t{y} + count) * header.row_size);
      rows(y, count);
    }
  }
  if (!read_end(reader)) fail(std::string("damaged PNG file: ") + reader.transfer.message);
  result.levels.push_back({static_cast<int>(header.width), static_cast<int>(header.height), 0, static_cast<std::size_t>(size)});
  return result;
}

std::string write_png(const Picture& picture, int effort) {
  if (picture.levels.empty()) throw Error("a picture without pixels cannot be saved");
  if (compressed(picture.format)) return write_png(to_rgba8(picture), effort);
  std::string file;
  Writer writer;
  writer.transfer.output = &file;
  writer.png = png_create_write_struct(PNG_LIBPNG_VER_STRING, &writer.transfer, on_error, on_warning);
  if (writer.png != nullptr) writer.info = png_create_info_struct(writer.png);
  if (writer.info == nullptr) throw Error("not enough memory to write a PNG file");
  if (!write_all(writer, &picture, std::clamp(effort, 0, 9))) throw Error(std::string("a PNG file cannot be written: ") + writer.transfer.message);
  return file;
}

}  // namespace lanthorn
