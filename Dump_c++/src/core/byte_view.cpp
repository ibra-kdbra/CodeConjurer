#include "byte_view.h"

#include <algorithm>
#include <cstring>

#include "errors.h"
#include "text.h"

namespace abidump {

std::uint64_t ByteView::number(std::uint64_t offset, unsigned width, ByteOrder order) const {
    if (!contains(offset, width)) {
        throw DamagedFile("a value of " + std::to_string(width) + " bytes at " + hex(offset) +
                          " is outside its area of " + hex(size_) + " bytes");
    }
    const unsigned char* bytes = data_ + offset;
    std::uint64_t value = 0;
    if (order == ByteOrder::little) {
        for (unsigned i = width; i-- > 0;) value = (value << 8) | bytes[i];
    } else {
        for (unsigned i = 0; i < width; ++i) value = (value << 8) | bytes[i];
    }
    return value;
}

ByteView ByteView::part(std::uint64_t offset, std::uint64_t length) const {
    if (!contains(offset, length)) {
        throw DamagedFile("the range from " + hex(offset) + " with " + hex(length) + " bytes is outside its area of " +
                          hex(size_) + " bytes");
    }
    return {data_ + offset, static_cast<std::size_t>(length)};
}

std::optional<std::string_view> ByteView::terminated_text(std::uint64_t offset, std::uint64_t limit) const {
    if (offset >= size_) return std::nullopt;
    const std::uint64_t available = size_ - offset;
    // One byte more than the limit is searched, because the zero byte does not count.
    const std::size_t window = static_cast<std::size_t>(limit < available ? limit + 1 : available);
    const char* start = reinterpret_cast<const char*>(data_ + offset);
    const void* end = std::memchr(start, 0, window);
    if (end == nullptr) return std::nullopt;
    return std::string_view(start, static_cast<std::size_t>(static_cast<const char*>(end) - start));
}

}  // namespace abidump
