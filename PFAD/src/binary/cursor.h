// Bounds-checked reading of little-endian data from files that cannot be trusted.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace calltrace {

// Thrown when a file contradicts its own format. The text is meant for the user.
class FormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ByteView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    bool empty() const { return size == 0; }

    ByteView sub(std::uint64_t offset, std::uint64_t length) const {
        if (offset > size || length > size - offset) throw FormatError("a part lies outside of its section");
        return {data + offset, static_cast<std::size_t>(length)};
    }
};

class Cursor {
public:
    explicit Cursor(ByteView view, std::uint64_t position = 0) : view_(view) { seek(position); }

    std::uint64_t position() const { return position_; }
    std::uint64_t size() const { return view_.size; }
    bool atEnd() const { return position_ >= view_.size; }

    void seek(std::uint64_t position) {
        if (position > view_.size) throw FormatError("an offset points behind the end of its section");
        position_ = static_cast<std::size_t>(position);
    }

    void skip(std::uint64_t count) {
        if (count > view_.size - position_) throw FormatError("the data ends too early");
        position_ += static_cast<std::size_t>(count);
    }

    template <typename T>
    T fixed() {
        if (sizeof(T) > view_.size - position_) throw FormatError("the data ends too early");
        T value;
        std::memcpy(&value, view_.data + position_, sizeof(T));
        position_ += sizeof(T);
        return value;
    }

    std::uint8_t u8() { return fixed<std::uint8_t>(); }
    std::uint16_t u16() { return fixed<std::uint16_t>(); }
    std::uint32_t u32() { return fixed<std::uint32_t>(); }
    std::uint64_t u64() { return fixed<std::uint64_t>(); }

    // Unsigned number of 1 to 8 bytes.
    std::uint64_t unsignedOf(std::size_t bytes) {
        if (bytes > 8 || bytes > view_.size - position_) throw FormatError("the data ends too early");
        std::uint64_t value = 0;
        std::memcpy(&value, view_.data + position_, bytes);
        position_ += bytes;
        return value;
    }

    // Offset of a 32-bit or 64-bit debug information unit.
    std::uint64_t offset(unsigned offsetSize) { return offsetSize == 8 ? u64() : u32(); }

    std::uint64_t uleb() {
        std::uint64_t value = 0;
        for (unsigned shift = 0;; shift += 7) {
            const std::uint8_t byte = u8();
            if (shift < 64) value |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
            if (!(byte & 0x80)) return value;
        }
    }

    std::int64_t sleb() {
        std::uint64_t value = 0;
        unsigned shift = 0;
        std::uint8_t byte;
        do {
            byte = u8();
            if (shift < 64) value |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
            shift += 7;
        } while (byte & 0x80);
        if (shift < 64 && (byte & 0x40)) value |= ~std::uint64_t{0} << shift;
        return static_cast<std::int64_t>(value);
    }

    std::string_view text() {
        const auto* start = view_.data + position_;
        const void* end = position_ < view_.size ? std::memchr(start, 0, view_.size - position_) : nullptr;
        if (!end) throw FormatError("a name has no end");
        const auto length = static_cast<std::size_t>(static_cast<const std::uint8_t*>(end) - start);
        position_ += length + 1;
        return {reinterpret_cast<const char*>(start), length};
    }

    ByteView bytes(std::uint64_t count) {
        const ByteView part = view_.sub(position_, count);
        position_ += part.size;
        return part;
    }

private:
    ByteView view_;
    std::size_t position_ = 0;
};

}  // namespace calltrace
