// A type with one value, for places where a type is needed and there is nothing to say.
#ifndef KIT_NOTHING_HPP
#define KIT_NOTHING_HPP

#include <compare>

namespace kit {

struct nothing {
    friend constexpr bool operator==(nothing, nothing) noexcept { return true; }
    friend constexpr std::strong_ordering operator<=>(nothing, nothing) noexcept { return std::strong_ordering::equal; }
};

} // namespace kit

#endif
