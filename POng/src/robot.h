// The computer player on the left side.
#pragma once

#include "match.h"

#include <deque>

namespace pong {

enum class Level { Easy, Normal, Hard };

// It sees what a person sees, the place and the movement of the ball, and it sees it a moment later. From that it
// guesses where the ball will arrive, with an error, and goes there with limited speed.
class Robot {
public:
    struct Skill {
        double speed;  // units per second
        double delay;  // seconds until it sees a change
        double error;  // greatest error of its guess in units, up or down
    };

    Robot(Level level, std::uint64_t seed);

    // Called once for each step. `ball` is empty while there is no rally.
    PaddleOrder decide(const Ball* ball);

    static Skill skillOf(Level level);

private:
    struct Sight {
        bool inPlay = false;
        Ball ball;
    };

    Skill skill_;
    Chance chance_;
    std::deque<Sight> sights_; // from the oldest one, which it sees now, to the newest
    bool isComing_ = false;
    double target_ = kMiddle;
};

} // namespace pong
