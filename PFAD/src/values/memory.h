// Reading the memory of the observed program.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

namespace calltrace {

class Memory {
public:
    virtual ~Memory() = default;
    // Copies up to `size` bytes and returns how many could be read before the first unreadable one.
    virtual std::size_t read(std::uint64_t address, void* out, std::size_t size) const = 0;

    bool readAll(std::uint64_t address, void* out, std::size_t size) const { return read(address, out, size) == size; }
    template <typename T>
    std::optional<T> value(std::uint64_t address) const {
        T result;
        if (!readAll(address, &result, sizeof(T))) return std::nullopt;
        return result;
    }
};

// The place of a value: somewhere in memory, or a copy of registers.
class Place {
public:
    enum class Status { Ok, Unreadable, Lost };

    static Place inMemory(const Memory& memory, std::uint64_t address) { return Place(memory, address); }
    // `known` tells for each byte whether the compiler has kept it; empty means all.
    static Place inBytes(const Memory& memory, std::vector<std::uint8_t> bytes, std::vector<bool> known = {}) {
        Place place(memory, 0);
        place.bytes_ = std::make_shared<Copy>(Copy{std::move(bytes), std::move(known)});
        return place;
    }

    Status read(std::uint64_t offset, void* out, std::size_t size) const {
        const std::uint64_t start = position_ + offset;
        if (!bytes_) return memory_->readAll(start, out, size) ? Status::Ok : Status::Unreadable;
        if (start > bytes_->data.size() || size > bytes_->data.size() - start) return Status::Lost;
        for (std::size_t i = 0; i < size && !bytes_->known.empty(); ++i)
            if (!bytes_->known[start + i]) return Status::Lost;
        if (size > 0) std::memcpy(out, bytes_->data.data() + start, size);
        return Status::Ok;
    }

    // Whether nothing of the next `size` bytes is left.
    bool isLost(std::uint64_t size) const {
        if (!bytes_) return false;
        for (std::uint64_t i = position_; i - position_ < size && i < bytes_->data.size(); ++i)
            if (bytes_->known.empty() || bytes_->known[i]) return false;
        return true;
    }

    Place part(std::uint64_t offset) const {
        Place place = *this;
        place.position_ += offset;
        return place;
    }

    bool hasAddress() const { return !bytes_; }
    std::uint64_t address() const { return position_; }
    const Memory& memory() const { return *memory_; }

private:
    struct Copy {
        std::vector<std::uint8_t> data;
        std::vector<bool> known;
    };

    Place(const Memory& memory, std::uint64_t position) : memory_(&memory), position_(position) {}

    const Memory* memory_;
    std::uint64_t position_;
    std::shared_ptr<const Copy> bytes_;
};

}  // namespace calltrace
