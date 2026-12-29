#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace vitefa {

// Binary form of records and messages: little-endian numbers, texts and lists with a 32 bit count in front.
// A structure takes part by offering
//     template <class Self, class Archive> static void visit(Self& self, Archive& ar) { ar(self.a, self.b); }
// so that writing and reading can not get out of step. An enumeration takes part through enum_count().

class Encoder {
 public:
  template <class... T>
  void operator()(const T&... values) {
    (put(values), ...);
  }
  std::string& out() { return out_; }
  std::string take() { return std::move(out_); }

 private:
  template <class T>
  void put(const T& value) {
    if constexpr (std::is_same_v<T, bool>) {
      put(static_cast<std::uint8_t>(value ? 1 : 0));
    } else if constexpr (std::is_enum_v<T>) {
      put(static_cast<std::uint8_t>(value));
    } else if constexpr (std::is_integral_v<T>) {
      const auto bits = static_cast<std::make_unsigned_t<T>>(value);
      for (std::size_t i = 0; i < sizeof(T); ++i) out_ += static_cast<char>((bits >> (8 * i)) & 0xFF);
    } else {
      T::visit(value, *this);
    }
  }
  void put(const std::string& text) {
    put(static_cast<std::uint32_t>(text.size()));
    out_ += text;
  }
  template <class T>
  void put(const std::vector<T>& list) {
    put(static_cast<std::uint32_t>(list.size()));
    for (const T& item : list) put(item);
  }
  template <class T>
  void put(const std::optional<T>& value) {
    put(value.has_value());
    if (value) put(*value);
  }

  std::string out_;
};

// Never reads outside of the text and never reserves more memory than the text can justify.
class Decoder {
 public:
  explicit Decoder(std::string_view in) : in_(in) {}

  template <class... T>
  void operator()(T&... values) {
    (get(values), ...);
  }
  bool ok() const { return ok_; }
  bool complete() const { return ok_ && in_.empty(); }

 private:
  template <class T>
  void get(T& value) {
    if constexpr (std::is_same_v<T, bool>) {
      std::uint8_t byte = 0;
      get(byte);
      if (byte > 1) ok_ = false;
      value = byte == 1;
    } else if constexpr (std::is_enum_v<T>) {
      std::uint8_t byte = 0;
      get(byte);
      if (byte >= enum_count(T{})) {
        ok_ = false;
        byte = 0;
      }
      value = static_cast<T>(byte);
    } else if constexpr (std::is_integral_v<T>) {
      std::make_unsigned_t<T> bits = 0;
      const std::string_view raw = take(sizeof(T));
      for (std::size_t i = 0; i < raw.size(); ++i) {
        bits = static_cast<std::make_unsigned_t<T>>(
            bits | (static_cast<std::make_unsigned_t<T>>(static_cast<unsigned char>(raw[i])) << (8 * i)));
      }
      value = static_cast<T>(bits);
    } else {
      T::visit(value, *this);
    }
  }
  void get(std::string& text) {
    std::uint32_t length = 0;
    get(length);
    text = std::string(take(length));
  }
  template <class T>
  void get(std::vector<T>& list) {
    std::uint32_t count = 0;
    get(count);
    list.clear();
    if (count > in_.size()) ok_ = false;  // every item takes at least one byte
    for (std::uint32_t i = 0; i < count && ok_; ++i) get(list.emplace_back());
  }
  template <class T>
  void get(std::optional<T>& value) {
    bool present = false;
    get(present);
    value.reset();
    if (present && ok_) get(value.emplace());
  }

  std::string_view take(std::size_t length) {
    if (!ok_ || length > in_.size()) {
      ok_ = false;
      return {};
    }
    const std::string_view result = in_.substr(0, length);
    in_.remove_prefix(length);
    return result;
  }

  std::string_view in_;
  bool ok_ = true;
};

template <class T>
std::string encode(const T& value) {
  Encoder encoder;
  encoder(value);
  return encoder.take();
}

// False if the bytes are not exactly one value of this kind.
template <class T>
bool decode(std::string_view bytes, T& value) {
  Decoder decoder(bytes);
  decoder(value);
  return decoder.complete();
}

// CRC-32 as in IEEE 802.3. The result of one call can be the start of the next.
std::uint32_t crc32(std::string_view bytes, std::uint32_t start = 0);

}  // namespace vitefa
