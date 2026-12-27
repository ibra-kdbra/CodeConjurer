#pragma once

#include "runtime/runtime.h"

#include <cstdint>
#include <string_view>

namespace jsteps {

// Text that a function of the library puts together piece by piece. Its memory
// counts as memory of the script from the beginning, so that a long text reaches
// the limit before the system runs out of memory. A text that gets longer than
// strings can be raises a RangeError.
class TextBuilder {
public:
    explicit TextBuilder(Runtime& runtime) : runtime_(runtime) {}
    ~TextBuilder();
    TextBuilder(const TextBuilder&) = delete;
    TextBuilder& operator=(const TextBuilder&) = delete;

    void add(char16_t unit) {
        if (size_ == capacity_) {
            grow(1);
        }
        units_[size_++] = unit;
    }
    void add(std::u16string_view units);
    void add(std::string_view ascii);
    void repeat(std::u16string_view units, std::uint64_t times);
    void insert(std::uint32_t at, std::string_view ascii);

    std::uint32_t size() const { return size_; }
    void shorten(std::uint32_t size) { size_ = size; }
    std::u16string_view view() const { return {units_, size_}; }

    // Makes the string. A long text is handed over without a copy, and the
    // builder is empty afterwards.
    String* finish();

private:
    void grow(std::uint64_t more);
    void setCapacity(std::uint32_t capacity);

    Runtime& runtime_;
    char16_t* units_ = nullptr;
    std::uint32_t size_ = 0;
    std::uint32_t capacity_ = 0;
};

}  // namespace jsteps
