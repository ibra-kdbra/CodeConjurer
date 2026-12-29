// Recorded runs: what the player did in every step, and where it ended.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/run.hpp"

namespace marble {

// Raised when the rules change in a way that lets old replays end differently.
inline constexpr int replayFormat = 1;

class Replay {
public:
    // The same steering for a number of steps.
    struct Stretch {
        std::int64_t steps;
        Steering steering;
    };

    int levelNumber = 0;             // 0: a level from a file
    std::string levelName;
    std::string levelSum;
    std::string program;             // version that wrote it
    std::optional<std::int64_t> result;  // steps to the flag, nothing if it was not reached

    void clear() { stretches_.clear(); total_ = 0; }
    void add(const Steering& steering, std::int64_t steps = 1);
    std::int64_t length() const { return total_; }
    const std::vector<Stretch>& stretches() const { return stretches_; }

    std::string text() const;
    // Throws TextError with the number of the damaged line.
    static Replay read(std::string_view text);
    static Replay readFile(const std::string& path);

    // Gives back the steering step by step.
    class Reader {
    public:
        explicit Reader(const Replay& replay) : replay_(&replay) {}
        std::optional<Steering> next();

    private:
        const Replay* replay_;
        std::size_t stretch_ = 0;
        std::int64_t used_ = 0;
    };

private:
    std::vector<Stretch> stretches_;
    std::int64_t total_ = 0;
};

// Calculates the whole replay on its level and returns the run at its end. `state` is rolling if the inputs ended
// before anything happened.
Run playReplay(const Replay& replay, const Level& level);

// "0:20.567" from a number of steps, rounded to thousandths; stops at 99:59.999.
std::string timeText(std::int64_t steps);
// "00:20:34": minutes, seconds and sixtieths, as shown while playing.
std::string clockText(std::int64_t steps);

}  // namespace marble
