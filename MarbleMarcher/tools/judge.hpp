// Measures a course: how far simple ways of playing get, whether the flag can be seen from the start, and how hard
// the stored run is.
#pragma once

#include <cstdint>
#include <optional>

#include "core/level.hpp"
#include "core/replay.hpp"

namespace marble {

inline constexpr std::int64_t playerPatience = 60 * stepsPerSecond;  // how long the simple players try

// Holds these keys with the start heading and never turns. The steps to the flag, if it is reached.
std::optional<std::int64_t> straightPlayer(const Level& level, std::uint8_t keys);
// The fastest of the eight ways to hold one or two keys.
std::optional<std::int64_t> anyStraightPlayer(const Level& level);
// Holds "ahead" and turns the camera towards the flag at every step.
std::optional<std::int64_t> greedyPlayer(const Level& level);

// Pixels of the picture at GO (320 x 180) that change if the flag and its light are taken away.
int flagPixels(const Level& level);

// Mean step in brightness (0 to 255) between neighbouring pixels in the lower two thirds of the picture at GO
// (320 x 180): high where the picture is noise of details that are smaller than a pixel.
double speckle(const Level& level);

// Does the flag stand on ground? A marble that is laid down at its foot stays there. In a moving landscape the ground may
// rise and sink a little.
bool flagStands(const Level& level);

// How much there is to see on the way: the mean step in brightness (0 to 255) between neighbouring pixels in the lower
// two thirds of pictures of the run (160 x 90). A bare table gives less than 1.
double scenery(const Level& level, const Replay& run);

// Counts how often a way turns by more than a sixth of a circle, at once or little by little.
class TurnCounter {
public:
    // `least`: shorter movements are added up first.
    void visit(const vec3& at, const vec3& up, real least);
    int turns() const { return turns_; }

private:
    std::optional<vec3> last_;
    vec3 heading_;
    int turns_ = 0;
};

struct Difficulty {
    double seconds = 0;    // length of the run
    double falls = 0;      // share of short random disturbances of the run that end in a loss
    int turns = 0;         // see TurnCounter
    double detour = 0;     // length of the way divided by the straight distance
    bool direct = false;   // the straight line from start to flag is free
    double number() const { return seconds + 20 * falls + 0.3 * turns; }
};
Difficulty difficultyOf(const Level& level, const Replay& run);

}  // namespace marble
