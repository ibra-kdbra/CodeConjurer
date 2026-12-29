// Description of a landscape by numbers, and the solid that these numbers make at one moment.
#pragma once

#include <array>
#include <cstdint>

#include "core/lanes.hpp"
#include "core/scene.hpp"
#include "core/surface.hpp"

namespace marble {

inline constexpr int stepsPerSecond = 60;
inline constexpr int mostMirrors = 8;
inline constexpr int mostRounds = 24;

struct Mirror {
    vec3 normal;    // points to the side that is kept
    real distance = 0;
};

enum class Trim : int { nothing = 0, plane = 1, ball = 2 };

struct Shape {
    std::array<Mirror, mostMirrors> mirrors{};
    int mirrorCount = 0;
    int rounds = 0;
    real scale = 2;     // enlargement in each round
    vec3 turn;          // degrees about x, then y, then z
    vec3 shift;
    vec3 leafHalf;      // rounded box at the end of the folding
    real leafRound = 1;
    Trim cut = Trim::nothing;   // everything above the plane or outside the ball is taken away
    real cutSize = 0;
    Trim core = Trim::nothing;  // round table or ball that is added
    real coreSize = 0;          // height of the table top or radius of the ball
    real coreWide = 0;          // radius of the table

    vec3 swingTurn;     // moving landscapes: largest deviation of turn and shift
    vec3 swingShift;
    real swingPeriod = 0;  // seconds, 0 for a landscape that stands still

    bool moves() const { return swingPeriod > 0; }
    Landscape at(real step) const;  // step 0 is GO; parts of a step are for pictures
};

// The landscape as something the marble can touch. `before` is the landscape one step earlier.
class Solid final : public Surface {
public:
    explicit Solid(const Landscape& now) : now_(now), before_(now), lanes_(now) {}
    Solid(const Landscape& before, const Landscape& now) : now_(now), before_(before), lanes_(now), moves_(true) {}

    real clearance(const vec3& p) const override { return now_.landscapeDistance(p); }
    void clearances(const vec3* points, int count, real* results) const override;
    Slope slope(const vec3& p) const override;
    vec3 drift(const vec3& p) const override;
    bool moves() const override { return moves_; }
    const Landscape& landscape() const { return now_; }

private:
    Landscape now_;
    Landscape before_;
    lanes::Landscape lanes_;
    bool moves_ = false;
};

}  // namespace marble
