// Undo and redo of settings.
#pragma once

#include <string>
#include <vector>

#include "settings.hpp"

namespace nimbus {

// Remembers what was changed, not whole states: undoing a change of the sun does not move the camera back that has flown
// on since then.
class History {
public:
    // Several changes of the same single setting become one if less than `together` seconds lie between them, as when a
    // slider is dragged. `now` is any clock in seconds.
    void add(const Settings& before, const Settings& after, double now);
    bool canUndo() const { return done_ > 0; }
    bool canRedo() const { return done_ < changes_.size(); }
    void undo(Settings& settings);
    void redo(Settings& settings);

    static constexpr double together = 1;
    static constexpr std::size_t longest = 200;

private:
    struct Value {
        Id id;
        double before;
        double after;
    };
    struct Change {
        std::vector<Value> values;
        std::string fileBefore;
        std::string fileAfter;
    };
    std::vector<Change> changes_;
    std::size_t done_ = 0;
    double last_ = -1e9;
};

}  // namespace nimbus
