// Reading numbers and text from bytes that nobody has checked yet.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace abidump {

enum class ByteOrder { little, big };

/// Sum and difference of numbers from a file. A damaged file can have numbers for which the usual operators are undefined.
inline std::int64_t add(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) + static_cast<std::uint64_t>(b));
}
inline std::int64_t subtract(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
}

/// A range of bytes that belongs to somebody else. Every access is checked against the length; numbers are put
/// together byte by byte, so neither the alignment nor the byte order of this machine matters.
class ByteView {
public:
    ByteView() = default;
    ByteView(const unsigned char* data, std::size_t size) : data_(data), size_(size) {}

    std::size_t size() const { return size_; }
    const unsigned char* data() const { return data_; }

    /// True if `length` bytes from `offset` on exist. Cannot overflow.
    bool contains(std::uint64_t offset, std::uint64_t length) const {
        return offset <= size_ && length <= size_ - offset;
    }

    /// The unsigned number of `width` bytes (1 to 8) at `offset`. Throws DamagedFile outside the range.
    std::uint64_t number(std::uint64_t offset, unsigned width, ByteOrder order) const;

    /// A part of the range. Throws DamagedFile if it is not completely inside.
    ByteView part(std::uint64_t offset, std::uint64_t length) const;

    /// The text from `offset` up to the next zero byte. Nothing if there is no zero byte, if the offset is
    /// outside, or if the text is longer than `limit`.
    std::optional<std::string_view> terminated_text(std::uint64_t offset, std::uint64_t limit = UINT64_MAX) const;

    std::string_view as_text() const { return {reinterpret_cast<const char*>(data_), size_}; }

private:
    const unsigned char* data_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace abidump
