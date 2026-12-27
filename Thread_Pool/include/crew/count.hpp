#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace crew {

/// A number from 1, or nothing. Takes every integer type and looks at the value before it is converted, so that -1
/// is refused instead of becoming the largest unsigned number. Zero and negative numbers throw std::invalid_argument.
class Count {
public:
    constexpr Count() noexcept = default;

    template <class Integer,
              std::enable_if_t<std::is_integral_v<Integer> && !std::is_same_v<Integer, bool>, int> = 0>
    constexpr Count(Integer value) : value_(checked(value)) {}

    constexpr bool given() const noexcept { return value_ != 0; }
    constexpr std::size_t value_or(std::size_t other) const noexcept { return given() ? value_ : other; }

private:
    template <class Integer>
    static constexpr std::size_t checked(Integer value) {
        if (value <= 0) throw std::invalid_argument("a number from 1 is needed, not " + std::to_string(value));
        if (static_cast<std::uintmax_t>(value) > std::numeric_limits<std::size_t>::max())
            throw std::invalid_argument(std::to_string(value) + " is too large");
        return static_cast<std::size_t>(value);
    }

    std::size_t value_ = 0; // 0 means "nothing"
};

/// Threads: one per hardware thread. Blocks of a parallel loop: a size that suits the range and the pool.
inline constexpr Count automatic{};
/// Queue capacity: no limit.
inline constexpr Count unlimited{};

} // namespace crew
