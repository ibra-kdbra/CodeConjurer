#include "runtime/text_builder.h"

#include <algorithm>
#include <cstdlib>
#include <new>

namespace jsteps {

TextBuilder::~TextBuilder() {
    runtime_.heap.discharge(capacity_ * sizeof(char16_t));
    std::free(units_);
}

void TextBuilder::setCapacity(std::uint32_t capacity) {
    if (capacity > capacity_) {
        runtime_.heap.check((capacity - capacity_) * sizeof(char16_t));
    }
    auto* memory = static_cast<char16_t*>(std::realloc(units_, capacity * sizeof(char16_t)));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    units_ = memory;
    runtime_.heap.discharge(capacity_ * sizeof(char16_t));
    capacity_ = capacity;
    runtime_.heap.charge(capacity_ * sizeof(char16_t));
}

void TextBuilder::grow(std::uint64_t more) {
    if (more > kMaxStringLength - size_) {
        runtime_.raise(ErrorType::Range, "Invalid string length");
    }
    const auto needed = static_cast<std::uint32_t>(size_ + more);
    // Twice as much, but near the limit of the memory only half of what is left.
    // The number of steps stays small in both cases.
    const Heap& heap = runtime_.heap;
    const std::size_t left = heap.limit() - std::min(heap.bytes(), heap.limit());
    const std::size_t extra = std::min<std::size_t>(std::max<std::uint32_t>(capacity_, 64), left / 2 / sizeof(char16_t));
    setCapacity(std::max(needed, static_cast<std::uint32_t>(std::min<std::size_t>(capacity_ + extra, kMaxStringLength))));
}

void TextBuilder::add(std::u16string_view units) {
    if (units.size() > capacity_ - size_) {
        grow(units.size());
    }
    std::copy(units.begin(), units.end(), units_ + size_);
    size_ += static_cast<std::uint32_t>(units.size());
}

void TextBuilder::add(std::string_view ascii) {
    if (ascii.size() > capacity_ - size_) {
        grow(ascii.size());
    }
    std::copy(ascii.begin(), ascii.end(), units_ + size_);
    size_ += static_cast<std::uint32_t>(ascii.size());
}

void TextBuilder::repeat(std::u16string_view units, std::uint64_t times) {
    if (units.empty() || times == 0) {
        return;
    }
    if (times > kMaxStringLength || units.size() * times > capacity_ - size_) {
        grow(times > kMaxStringLength ? times : units.size() * times);
    }
    for (std::uint64_t i = 0; i < times; ++i) {
        add(units);
    }
}

void TextBuilder::insert(std::uint32_t at, std::string_view ascii) {
    const std::uint32_t old = size_;
    add(ascii);
    std::rotate(units_ + at, units_ + old, units_ + size_);
}

String* TextBuilder::finish() {
    // Short texts lie behind their cell, see makeString().
    if (size_ <= kLongText) {
        String* text = makeString(runtime_.heap, view());
        size_ = 0;
        return text;
    }
    setCapacity(size_);
    auto* text = runtime_.heap.make<String>(0, size_);
    text->units = units_;
    text->ownsUnits = true;  // and with it what was charged for them
    units_ = nullptr;
    size_ = capacity_ = 0;
    return text;
}

}  // namespace jsteps
