#include "console/memory_guard.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace algo {
namespace {

std::atomic<std::uint64_t> limit{std::uint64_t{1} << 30};
std::atomic<std::uint64_t> used{0};

// The size of each block is kept in front of it.
constexpr std::size_t kFront = alignof(std::max_align_t) > sizeof(std::size_t) ? alignof(std::max_align_t)
                                                                               : sizeof(std::size_t);

// What a block takes from the system: with its front, a number that malloc keeps, and rounded up as
// malloc does it. For the many small lists of a graph this is several times their size.
constexpr std::size_t kUnit = 16;
constexpr std::size_t kLargest = static_cast<std::size_t>(-1) - kFront - sizeof(std::size_t) - kUnit;
constexpr std::size_t costOf(std::size_t size) {
    return (size + kFront + sizeof(std::size_t) + kUnit - 1) / kUnit * kUnit;
}

// Null if the limit is reached.
void* allocate(std::size_t size) noexcept {
    if (size > kLargest) return nullptr;
    const std::uint64_t cost = costOf(size);
    const std::uint64_t before = used.fetch_add(cost, std::memory_order_relaxed);
    if (cost <= limit && before <= limit - cost) {
        if (void* block = std::malloc(size + kFront)) {
            *static_cast<std::size_t*>(block) = size;
            return static_cast<char*>(block) + kFront;
        }
    }
    used.fetch_sub(cost, std::memory_order_relaxed);
    return nullptr;
}

void* allocateOrThrow(std::size_t size) {
    if (void* block = allocate(size)) return block;
    throw std::bad_alloc();
}

void release(void* pointer) {
    if (pointer == nullptr) return;
    void* block = static_cast<char*>(pointer) - kFront;
    used.fetch_sub(costOf(*static_cast<std::size_t*>(block)), std::memory_order_relaxed);
    std::free(block);
}

} // namespace

void setMemoryLimit(std::uint64_t bytes) { limit = bytes; }
std::uint64_t memoryLimit() { return limit; }
std::uint64_t memoryLeft() {
    const std::uint64_t now = used;
    return now < limit ? limit - now : 0;
}

} // namespace algo

// All forms are replaced together: a block has to come from the same place that takes it back.
// The standard library uses the forms with nothrow, too, for example in std::stable_sort.
void* operator new(std::size_t size) { return algo::allocateOrThrow(size); }
void* operator new[](std::size_t size) { return algo::allocateOrThrow(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return algo::allocate(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return algo::allocate(size); }
void operator delete(void* pointer) noexcept { algo::release(pointer); }
void operator delete[](void* pointer) noexcept { algo::release(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { algo::release(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { algo::release(pointer); }
void operator delete(void* pointer, const std::nothrow_t&) noexcept { algo::release(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { algo::release(pointer); }
