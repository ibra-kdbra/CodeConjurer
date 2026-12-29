// Little-endian numbers from and to files.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "lanthorn/error.h"

namespace lanthorn {

// Reads a file from the front. Every function throws FileError if the file has too few bytes left.
class ByteReader {
 public:
  ByteReader(std::string_view bytes, std::string name) : bytes_(bytes), name_(std::move(name)) {}

  std::size_t position() const { return position_; }
  std::size_t left() const { return bytes_.size() - position_; }
  [[noreturn]] void fail(const std::string& text) const { throw FileError(name_ + ": " + text); }

  std::string_view take(std::uint64_t count) {
    if (count > left()) fail("the file is too short, " + std::to_string(count) + " bytes expected at " + std::to_string(position_) + ", " + std::to_string(left()) + " are left");
    const std::string_view result = bytes_.substr(position_, static_cast<std::size_t>(count));
    position_ += static_cast<std::size_t>(count);
    return result;
  }
  std::uint8_t u8() { return static_cast<std::uint8_t>(take(1)[0]); }
  std::uint16_t u16() { return number<std::uint16_t>(); }
  std::uint32_t u32() { return number<std::uint32_t>(); }
  std::uint64_t u64() { return number<std::uint64_t>(); }
  float f32() {
    const std::uint32_t bits = u32();
    float value = 0;
    std::memcpy(&value, &bits, sizeof value);
    return value;
  }
  // A text that ends with a zero byte.
  std::string text() {
    const std::size_t end = bytes_.find('\0', position_);
    if (end == std::string_view::npos) fail("a text at " + std::to_string(position_) + " has no end");
    std::string result(take(end - position_));
    ++position_;
    return result;
  }
  // A number of things that follow, checked against the rest of the file before anybody takes memory for them.
  std::uint32_t count(const char* what, std::uint64_t smallest_size) {
    const std::uint32_t result = u32();
    if (std::uint64_t{result} * smallest_size > left()) fail(std::to_string(result) + " " + what + " do not fit into the file");
    return result;
  }

 private:
  template <typename T>
  T number() {
    const std::string_view raw = take(sizeof(T));
    T value = 0;
    for (std::size_t i = sizeof(T); i > 0; --i) value = static_cast<T>(static_cast<std::uint64_t>(value) << 8U | static_cast<std::uint8_t>(raw[i - 1]));
    return value;
  }
  std::string_view bytes_;
  std::string name_;
  std::size_t position_ = 0;
};

template <typename T>
void put(std::string& out, T value) {
  for (std::size_t i = 0; i < sizeof(T); ++i) out += static_cast<char>(static_cast<std::uint64_t>(value) >> (8 * i) & 0xFFU);
}
inline void put(std::string& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put(out, bits);
}

}  // namespace lanthorn
