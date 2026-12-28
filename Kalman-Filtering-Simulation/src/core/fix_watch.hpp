#pragma once

#include <cstddef>
#include <optional>

#include "fix_history.hpp"

namespace kfs {

/// The way out of a lock-out. A filter that is wrong and sure of itself rejects every good fix. Several rejected fixes
/// in a row that agree with each other are therefore believed more than the filter.
class FixWatch {
public:
    static constexpr std::size_t patience = 5;

    void accepted() { streak_ = 0; }

    /// Returns true if it is time to start anew. The last streak() fixes are those that speak against the filter.
    bool rejected(const Fix& fix, const FixHistory& history) {
        if (last_ && fix.position == last_->position) return false;  // a stuck receiver says nothing new
        streak_ = streak_ > 0 && last_ && history.agree(fix, *last_) ? streak_ + 1 : 1;
        last_ = fix;
        return streak_ >= patience;
    }

    std::size_t streak() const { return streak_; }
    void reset() { *this = FixWatch(); }

private:
    std::size_t streak_ = 0;
    std::optional<Fix> last_;
};

}  // namespace kfs
