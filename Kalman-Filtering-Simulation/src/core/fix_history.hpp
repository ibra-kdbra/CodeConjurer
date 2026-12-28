#pragma once

#include <Eigen/Core>
#include <cstddef>
#include <deque>
#include <vector>

namespace kfs {

/// One GPS fix and what dead reckoning knew at that moment.
struct Fix {
    double time = 0.0;
    Eigen::Vector2d position{0, 0};
    // The path that the vehicle would have taken since time 0 at a speed of 1 m/s, starting along the x axis, and its
    // heading. The second version assumes a slightly different gyro offset; the difference gives the derivative.
    Eigen::Vector2d path[2] = {{0, 0}, {0, 0}};
    double turned[2] = {0.0, 0.0};
};

/// Remembers fixes and finds those that can belong together. A single fix may be faulty, so nothing should be based on
/// one alone.
class FixHistory {
public:
    static constexpr double longest_memory = 60.0;  // s
    static constexpr std::size_t most_fixes = 1000;

    FixHistory(double noise, double max_speed) : noise_(noise), max_speed_(max_speed) {}

    void add(const Fix& fix);
    /// Number of fixes since the beginning or since keep_last(), also those that have been forgotten in the meantime.
    std::size_t seen() const { return seen_; }
    /// Forgets all but the last `count` fixes.
    void keep_last(std::size_t count);

    /// Could a vehicle within its speed limit have caused both fixes? Allows for noise. Exactly equal positions do not
    /// count as agreement: a real receiver has noise, a stuck or broken one repeats itself.
    bool agree(const Fix& a, const Fix& b) const;

    /// The last fix, before it the most recent one that agrees with it, and so on backwards in time. Fixes that agree
    /// with neither neighbour are left out. A lone entry has nothing that confirms it.
    std::vector<Fix> chain() const;

private:
    double noise_;
    double max_speed_;
    std::deque<Fix> fixes_;
    std::size_t seen_ = 0;
};

}  // namespace kfs
