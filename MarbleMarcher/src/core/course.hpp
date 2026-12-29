// The course of a level as the player sees it: flight around the landscape, countdown, run, flag.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/camera.hpp"
#include "core/controls.hpp"
#include "core/replay.hpp"
#include "core/run.hpp"
#include "core/tricks.hpp"

namespace marble {

class Course {
public:
    enum class Phase { flight, descent, countdown, playing, won, watched };

    static constexpr int flightSteps = 13 * stepsPerSecond;
    static constexpr int hurry = 5;                     // times faster while the button is held
    static constexpr int descentSteps = 70;
    static constexpr int countdownSteps = 3 * stepsPerSecond;
    static constexpr int wonSteps = 5 * stepsPerSecond;
    static constexpr int resumeSteps = stepsPerSecond;  // short countdown after a longer pause
    static constexpr int flashSteps = 30;
    static constexpr double cameraReturn = 0.25;  // marble radii per step, back out after it had to come closer

    struct Start {
        bool flight = true;            // false: begins with the countdown
        std::optional<Replay> replay;  // is watched instead of played
    };

    // Direction of view, chosen by the player.
    struct Looking {
        double headingTurns = 0;
        double pitch = 24;
        double distance = 14;   // marble radii
    };

    struct Input {
        std::uint8_t keys = 0;
        std::uint16_t heading = 0;
        bool hurry = false;
        bool skip = false;    // ends the flight
        Looking looking;      // for flying freely
    };

    // What happened in a step and can be heard or shown.
    struct News {
        int count = 0;        // 3, 2 or 1
        bool go = false;
        double hit = 0;       // speed at a right angle to a surface, radii per second
        bool reached = false; // the flag, in this step
        bool fallen = false;
        bool crushed = false;
        bool over = false;    // the show at the flag or the watched run has ended
    };

    Course(const Level& level, int number, Start start);

    News step(const Input& input);
    // Back to the countdown; `reason` is shown with a flash if the marble was lost.
    void restart();
    void resumeAfterPause();   // the run waits for a second

    Phase phase() const { return phase_; }
    int number() const { return number_; }
    const Level& level() const { return level_; }
    const Run& run() const { return run_; }
    // The present attempt, or the one before if nothing has been done yet.
    const Replay& lastAttempt() const { return recording_.length() > 0 ? recording_ : previous_; }
    bool watching() const { return replay_.has_value(); }
    // Heading and pitch of a watched run or of a new start; the mouse continues from there.
    std::uint16_t firstHeading() const { return level_.startHeading(); }
    std::uint16_t lastHeading() const { return heading_; }

    std::int64_t clock() const { return run_.steps(); }   // steps since GO
    int countdown() const;     // 3, 2, 1 or 0
    double flash() const;      // 1 directly after a loss, fades to 0
    bool lastLossWasCrush() const { return crushedLast_; }
    int attempts() const { return attempts_; }

    // Tricks. From then on the run does not count any more until the level is started without them.
    void setTricks(const Tricks& tricks);
    bool counts() const { return !tricked_ && !watching(); }

    // The scene `part` of the way between the last step and the next.
    Scene picture(double part, const Looking& looking, int width, int height);

private:
    void enter(Phase phase);
    void useTricks();
    vec3 marbleAt(double part) const;
    View flyingView(const Looking& looking) const;
    void fly(const Input& input);

    Level original_;
    Level level_;
    int number_;
    std::optional<Replay> replay_;
    std::optional<Replay::Reader> reader_;
    Run run_;
    Replay recording_;
    Replay previous_;
    Tricks tricks_;
    Phase phase_ = Phase::flight;
    int inPhase_ = 0;
    int waiting_ = 0;
    int flash_ = 0;
    int attempts_ = 1;
    bool crushedLast_ = false;
    bool tricked_ = false;
    bool flying_ = false;
    vec3 flownTo_;
    std::uint16_t heading_ = 0;
    double reach_ = 14;        // distance the camera has now
    double reachTime_ = 0;     // moment of the last picture, in steps since the beginning of the level
    std::int64_t shown_ = 0;   // steps since the beginning of the level, for the flag
};

}  // namespace marble
