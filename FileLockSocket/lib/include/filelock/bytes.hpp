// Views of memory, big-endian integers, and a buffer that is wiped before it is released.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace filelock {

struct ByteView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    ByteView() = default;
    ByteView(const std::uint8_t* d, std::size_t n) : data(d), size(n) {}
    ByteView(const std::vector<std::uint8_t>& v) : data(v.data()), size(v.size()) {}
    template <std::size_t N>
    ByteView(const std::array<std::uint8_t, N>& a) : data(a.data()), size(N) {}
    explicit ByteView(std::string_view text)
        : data(reinterpret_cast<const std::uint8_t*>(text.data())), size(text.size()) {}

    /// `count` bytes from `offset` on; the caller guarantees that they exist.
    ByteView part(std::size_t offset, std::size_t count) const { return {data + offset, count}; }
};

struct MutableBytes {
    std::uint8_t* data = nullptr;
    std::size_t size = 0;

    MutableBytes() = default;
    MutableBytes(std::uint8_t* d, std::size_t n) : data(d), size(n) {}
    MutableBytes(std::vector<std::uint8_t>& v) : data(v.data()), size(v.size()) {}
    template <std::size_t N>
    MutableBytes(std::array<std::uint8_t, N>& a) : data(a.data()), size(N) {}

    MutableBytes part(std::size_t offset, std::size_t count) const { return {data + offset, count}; }
    operator ByteView() const { return {data, size}; }
};

/// Writes `value` big-endian over the whole of `out` (at most 8 bytes).
void storeBigEndian(std::uint64_t value, MutableBytes out);
/// Reads all of `in` (at most 8 bytes) as one big-endian number.
std::uint64_t loadBigEndian(ByteView in);
bool allZero(ByteView bytes);
std::string toHex(ByteView bytes);

/// Fixed-size buffer for passwords, keys and plaintext. It never reallocates, cannot be copied, and is
/// overwritten before its memory goes back. Small buffers come from OpenSSL's secure heap (locked in
/// memory, left out of core dumps) when the program has set one up.
class SecretBytes {
public:
    SecretBytes() = default;
    explicit SecretBytes(std::size_t size); // zero-filled
    explicit SecretBytes(ByteView content);
    ~SecretBytes();
    SecretBytes(SecretBytes&& other) noexcept;
    SecretBytes& operator=(SecretBytes&& other) noexcept;
    SecretBytes(const SecretBytes&) = delete;
    SecretBytes& operator=(const SecretBytes&) = delete;

    std::uint8_t* data() { return data_; }
    const std::uint8_t* data() const { return data_; }
    std::size_t size() const { return size_; }
    std::uint8_t& operator[](std::size_t i) { return data_[i]; }
    std::uint8_t operator[](std::size_t i) const { return data_[i]; }
    operator ByteView() const { return {data_, size_}; }
    MutableBytes all() { return {data_, size_}; }

    /// Drops everything behind the first `size` bytes and wipes it at once.
    void truncate(std::size_t size);

private:
    std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

} // namespace filelock
