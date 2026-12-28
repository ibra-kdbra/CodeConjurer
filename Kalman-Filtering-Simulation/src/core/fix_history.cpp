#include "fix_history.hpp"

namespace kfs {

void FixHistory::add(const Fix& fix) {
    fixes_.push_back(fix);
    ++seen_;
    while (fixes_.size() > most_fixes || fixes_.front().time < fix.time - longest_memory) fixes_.pop_front();
}

void FixHistory::keep_last(std::size_t count) {
    while (fixes_.size() > count) fixes_.pop_front();
    seen_ = fixes_.size();
}

bool FixHistory::agree(const Fix& a, const Fix& b) const {
    if (a.position == b.position) return false;
    // 5.3 sigma for the difference of two fixes corresponds to a probability of 99.9 %.
    const double limit = max_speed_ * std::abs(a.time - b.time) + 5.3 * noise_;
    return (a.position - b.position).squaredNorm() <= limit * limit;
}

std::vector<Fix> FixHistory::chain() const {
    std::vector<Fix> result;
    for (auto fix = fixes_.rbegin(); fix != fixes_.rend(); ++fix) {
        if (result.empty() || agree(result.back(), *fix)) result.push_back(*fix);
    }
    return result;
}

}  // namespace kfs
