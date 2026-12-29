// Finds ways through a level by trying them: a tree of calculated movements that grows over the landscape.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/replay.hpp"

namespace marble {

class Pathfinder {
public:
    struct Node {
        Marble marble;
        std::int64_t steps = 0;
        int parent = -1;
        std::uint8_t keys = 0;
        bool onGround = false;
    };

    struct Limits {
        int nodes = 20000;        // places to continue from
        std::int64_t steps = 3600;
        int hold = 12;            // steps for which the same keys are held
        real cell = 1.6;          // places closer than this, in radii, count as the same ...
        real speedCell = 14;      // ... if the speeds are as similar as this; 0: only slow, faster, fast
        bool rough = false;       // faster, but the runs do not hold exactly
    };

    // Grows the tree. With `towardsFlag` it prefers the direction of the flag and stops there; otherwise it covers the
    // surroundings in the order of time, as if there were no flag.
    Pathfinder(const Level& level, const Limits& limits, bool towardsFlag);

    const std::vector<Node>& nodes() const { return nodes_; }
    int fallen() const { return fallen_; }     // movements that ended below the limit
    // The run to the flag, if one was found.
    std::optional<Replay> solution() const;

private:
    std::vector<Node> nodes_;
    std::optional<Replay> solution_;
    int fallen_ = 0;
};

}  // namespace marble
