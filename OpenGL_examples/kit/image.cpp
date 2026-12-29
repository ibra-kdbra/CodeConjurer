#include "kit/image.h"

#include <fcntl.h>
#include <png.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "kit/error.h"

namespace kit {
namespace {

constexpr long kLargestSide = 65535;

Image decodePng(const std::vector<uint8_t>& bytes, const std::string& name) {
  png_image png{};
  png.version = PNG_IMAGE_VERSION;
  auto fail = [&]() -> Error {
    const std::string why = png.message;
    png_image_free(&png);
    return Error("cannot read '" + name + "': " + why);
  };
  if (!png_image_begin_read_from_memory(&png, bytes.data(), bytes.size())) throw fail();
  png.format = PNG_FORMAT_RGBA;
  // A compressed picture cannot be more than about 1032 times larger than its file. A header that
  // promises more is wrong, and nothing is allocated for it.
  if (PNG_IMAGE_SIZE(png) / 1032 / 4 > bytes.size() + 1) {
    png_image_free(&png);
    throw Error("cannot read '" + name + "': the file is too short for its size");
  }
  Image image(int(png.width), int(png.height));
  if (!png_image_finish_read(&png, nullptr, image.rgba.data(), 0, nullptr)) throw fail();
  return image;
}

class PpmReader {
 public:
  PpmReader(const std::vector<uint8_t>& bytes, const std::string& name) : bytes_(bytes), name_(name) {}

  Image read() {
    const bool text = bytes_[1] == '3';
    pos_ = 2;
    const long width = number(1, kLargestSide), height = number(1, kLargestSide), most = number(1, 65535);
    const size_t values = size_t(width) * size_t(height) * 3;
    const size_t bytesPerValue = most > 255 ? 2 : 1;
    if (!text) ++pos_;  // exactly one blank before the binary part
    const size_t rest = pos_ < bytes_.size() ? bytes_.size() - pos_ : 0;
    if (rest < (text ? values : values * bytesPerValue)) fail("the file is too short");
    Image image{int(width), int(height)};
    for (size_t i = 0; i < values; ++i) {
      long value;
      if (text) {
        value = number(0, most);
      } else {
        value = bytes_[pos_++];
        if (bytesPerValue == 2) value = value * 256 + bytes_[pos_++];
        if (value > most) fail("a value is larger than the stated maximum");
      }
      image.rgba[i / 3 * 4 + i % 3] = uint8_t((value * 255 + most / 2) / most);
      if (i % 3 == 2) image.rgba[i / 3 * 4 + 3] = 255;
    }
    return image;
  }

 private:
  [[noreturn]] void fail(const std::string& why) const { throw Error("cannot read '" + name_ + "': " + why); }

  long number(long least, long most) {
    auto blank = [](uint8_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    while (pos_ < bytes_.size() && (blank(bytes_[pos_]) || bytes_[pos_] == '#')) {
      if (bytes_[pos_] == '#')
        while (pos_ < bytes_.size() && bytes_[pos_] != '\n') ++pos_;
      else
        ++pos_;
    }
    if (pos_ == bytes_.size() || bytes_[pos_] < '0' || bytes_[pos_] > '9') fail("a number is missing");
    long value = 0;
    for (; pos_ < bytes_.size() && bytes_[pos_] >= '0' && bytes_[pos_] <= '9'; ++pos_) {
      value = value * 10 + (bytes_[pos_] - '0');
      if (value > most) fail("a number is too large");
    }
    if (value < least) fail("a number is too small");
    return value;
  }

  const std::vector<uint8_t>& bytes_;
  const std::string& name_;
  size_t pos_ = 0;
};

// Writes everything or throws with the reason of the system.
void writeAll(int file, const std::vector<uint8_t>& bytes, const std::string& name) {
  for (size_t done = 0; done < bytes.size();) {
    const ssize_t n = ::write(file, bytes.data() + done, bytes.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) throw Error("cannot write " + name + ": " + std::strerror(errno));
    done += size_t(n);
  }
}

}  // namespace

Image decodeImage(const std::vector<uint8_t>& bytes, const std::string& name) {
  static const uint8_t png[] = {0x89, 'P', 'N', 'G'};
  if (bytes.size() > 4 && std::equal(png, png + 4, bytes.begin())) return decodePng(bytes, name);
  if (bytes.size() > 2 && bytes[0] == 'P' && (bytes[1] == '3' || bytes[1] == '6')) return PpmReader(bytes, name).read();
  throw Error("cannot read '" + name + "': neither PNG nor PPM");
}

Image readImage(const std::string& path) {
  std::error_code ignored;
  if (std::filesystem::is_directory(path, ignored)) throw Error("cannot read '" + path + "': it is a folder");
  std::ifstream in(path, std::ios::binary);
  if (!in) throw Error("cannot read '" + path + "': " + std::strerror(errno));
  const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (in.bad()) throw Error("cannot read '" + path + "'");
  return decodeImage(bytes, path);
}

std::vector<uint8_t> encodePng(const Image& image) {
  png_image png{};
  png.version = PNG_IMAGE_VERSION;
  png.width = png_uint_32(image.width);
  png.height = png_uint_32(image.height);
  png.format = PNG_FORMAT_RGBA;
  std::vector<uint8_t> bytes(PNG_IMAGE_PNG_SIZE_MAX(png));
  png_alloc_size_t size = bytes.size();
  if (!png_image_write_to_memory(&png, bytes.data(), &size, 0, image.rgba.data(), 0, nullptr))
    throw Error(std::string("cannot make a PNG: ") + png.message);
  bytes.resize(size);
  return bytes;
}

std::vector<uint8_t> encodePpm(const Image& image) {
  const std::string head = "P6\n" + std::to_string(image.width) + " " + std::to_string(image.height) + "\n255\n";
  std::vector<uint8_t> bytes(head.begin(), head.end());
  bytes.reserve(bytes.size() + image.rgba.size() / 4 * 3);
  for (size_t i = 0; i < image.rgba.size(); i += 4) bytes.insert(bytes.end(), &image.rgba[i], &image.rgba[i] + 3);
  return bytes;
}

void writeImage(const Image& image, const std::string& path) {
  if (path == "-") {
    writeAll(STDOUT_FILENO, encodePpm(image), "to standard output");
    return;
  }
  const bool ppm = path.size() > 4 && path.compare(path.size() - 4, 4, ".ppm") == 0;
  const std::vector<uint8_t> bytes = ppm ? encodePpm(image) : encodePng(image);

  // A device or a pipe is written directly; only a normal file can be replaced by a new one.
  struct stat info {};
  const bool special = ::stat(path.c_str(), &info) == 0 && !S_ISREG(info.st_mode);
  std::string target = path;
  std::error_code ignored;
  if (std::filesystem::is_symlink(path, ignored)) target = std::filesystem::weakly_canonical(path, ignored).string();
  const std::string draft = special ? path : target + ".part" + std::to_string(::getpid());
  const int file = ::open(draft.c_str(), O_WRONLY | O_CLOEXEC | (special ? 0 : O_CREAT | O_TRUNC), 0666);
  if (file < 0) throw Error("cannot write '" + path + "': " + std::strerror(errno));
  try {
    writeAll(file, bytes, "'" + path + "'");
  } catch (...) {
    ::close(file);
    if (!special) ::unlink(draft.c_str());
    throw;
  }
  // Some file systems report a full disk only here.
  const bool closed = ::close(file) == 0;
  if (special) return;
  if (!closed || ::rename(draft.c_str(), target.c_str()) != 0) {
    const std::string why = std::strerror(errno);
    ::unlink(draft.c_str());
    throw Error("cannot write '" + path + "': " + why);
  }
}

Image flipped(const Image& image) {
  Image result(image.width, image.height);
  const size_t row = size_t(image.width) * 4;
  for (int y = 0; y < image.height; ++y)
    std::copy_n(image.at(0, y), row, result.at(0, image.height - 1 - y));
  return result;
}

}  // namespace kit
