// Keeps a range for a view: the address of a range with a name, or the range itself if it was a temporary object.
#ifndef KIT_DETAIL_RANGE_BOX_HPP
#define KIT_DETAIL_RANGE_BOX_HPP

#include <memory>
#include <utility>

namespace kit::detail {

template <class Range> class range_box {
    Range range_;

public:
    constexpr explicit range_box(Range&& range) : range_(std::move(range)) {}
    constexpr Range& get() noexcept { return range_; }
    constexpr const Range& get() const noexcept { return range_; }
};
template <class Range> class range_box<Range&> {
    Range* range_;

public:
    constexpr explicit range_box(Range& range) noexcept : range_(std::addressof(range)) {}
    constexpr Range& get() const noexcept { return *range_; }
};

} // namespace kit::detail

#endif
