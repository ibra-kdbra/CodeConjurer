#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "crew/detail/job.hpp"

namespace crew::detail {

/// The threads that work on one parallel loop: its caller and any number of helpers. Blocks are numbered from 0, and
/// whoever is free takes the next one.
struct Team {
    explicit Team(std::uint64_t block_count) : blocks(block_count) {}
    Team(const Team&) = delete;
    Team& operator=(const Team&) = delete;
    virtual ~Team() = default;

    virtual void run_block(std::uint64_t block) = 0;

    /// Runs blocks until none is left or one has failed. Returns the exception if it was one of this thread.
    std::exception_ptr work() noexcept {
        try {
            while (!failed.load(std::memory_order_relaxed)) {
                const std::uint64_t block = next.fetch_add(1, std::memory_order_relaxed);
                // Every thread goes past the end at most once, so the counter cannot come round to 0 again.
                if (block >= blocks) break;
                run_block(block);
            }
        } catch (...) {
            failed.store(true, std::memory_order_relaxed);
            return std::current_exception();
        }
        return nullptr;
    }

    const std::uint64_t blocks;
    std::atomic<std::uint64_t> next{0};
    std::atomic<bool> failed{false};
    // Protected by the mutex of the pool:
    std::size_t active = 0;      ///< helpers that are working now
    std::exception_ptr error;    ///< the first one
};

/// The part of a helper that waits in the queue.
class Helper final : public Job {
public:
    explicit Helper(Team& helped) : Job(&helped) {}
    std::exception_ptr run() noexcept override { return team->work(); }
};

/// Indices are counted in 64 unsigned bits, relative to the first one. The arithmetic wraps, which gives the right
/// distance for signed types and ranges up to the limits of a type.
template <class Index>
constexpr std::uint64_t distance(Index first, Index last) {
    static_assert(sizeof(Index) <= sizeof(std::uint64_t));
    return first < last ? static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first) : 0;
}

template <class Index>
constexpr Index advance(Index first, std::uint64_t steps) {
    return static_cast<Index>(static_cast<std::uint64_t>(first) + steps);
}

template <class Index, class Body>
class Loop final : public Team {
public:
    Loop(Index first, std::uint64_t length, std::uint64_t block_size, Body& body)
        : Team(length / block_size + (length % block_size != 0)), first_(first), length_(length),
          block_size_(block_size), body_(body) {}

    void run_block(std::uint64_t block) override {
        const std::uint64_t begin = block * block_size_;
        const std::uint64_t end = begin + std::min(block_size_, length_ - begin);
        std::invoke(body_, advance(first_, begin), advance(first_, end));
    }

private:
    const Index first_;
    const std::uint64_t length_;
    const std::uint64_t block_size_;
    Body& body_;
};

template <class T>
inline constexpr bool is_index = std::is_integral_v<T> && !std::is_same_v<T, bool>;

/// Converts one end of a range to the type of the whole range. A value that does not fit is an error of the caller:
/// parallel_for(-1, v.size(), ...) would otherwise begin far behind the end.
template <class Index, class From>
Index index_from(From value) {
    const auto converted = static_cast<Index>(value);
    if (static_cast<From>(converted) != value || (converted < Index()) != (value < From()))
        throw std::invalid_argument("the two ends of the range have different types and no common one that fits both");
    return converted;
}

} // namespace crew::detail
