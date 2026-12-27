#pragma once

#include "base/budget.h"

#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace jsteps {

// Read-only array whose elements live in an arena.
template <class T>
class Listed {
public:
    Listed() = default;
    Listed(const T* data, std::size_t size) : data_(data), size_(size) {}

    const T* begin() const { return data_; }
    const T* end() const { return data_ + size_; }
    const T& operator[](std::size_t i) const { return data_[i]; }
    const T& front() const { return data_[0]; }
    const T& back() const { return data_[size_ - 1]; }
    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }

private:
    const T* data_ = nullptr;
    std::size_t size_ = 0;
};

// Memory for many small objects that are released together. The syntax tree
// lives here, so releasing it needs no recursion however deep it is.
class Arena {
public:
    explicit Arena(Budget& budget) : budget_(budget) {}
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    template <class T, class... Args>
    T* make(Args&&... args) {
        static_assert(std::is_trivially_destructible_v<T>, "the arena never runs destructors");
        return new (allocate(sizeof(T), alignof(T))) T(std::forward<Args>(args)...);
    }

    template <class T>
    Listed<T> list(const std::vector<T>& items) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (items.empty()) {
            return {};
        }
        T* copy = static_cast<T*>(allocate(items.size() * sizeof(T), alignof(T)));
        std::uninitialized_copy(items.begin(), items.end(), copy);
        return {copy, items.size()};
    }

    void* allocate(std::size_t size, std::size_t alignment) {
        std::size_t start = (used_ + alignment - 1) & ~(alignment - 1);
        if (start + size > room_) {
            const std::size_t room = size > kBlock ? size : kBlock;
            budget_.take(room);
            room_ = room;
            blocks_.push_back(std::make_unique<Block[]>((room_ + sizeof(Block) - 1) / sizeof(Block)));
            start = 0;
        }
        used_ = start + size;
        return reinterpret_cast<std::byte*>(blocks_.back().get()) + start;
    }

private:
    struct alignas(std::max_align_t) Block {
        std::byte bytes[alignof(std::max_align_t)];
    };
    static constexpr std::size_t kBlock = 64 * 1024;

    Budget& budget_;
    std::vector<std::unique_ptr<Block[]>> blocks_;
    std::size_t used_ = 0;
    std::size_t room_ = 0;
};

}  // namespace jsteps
