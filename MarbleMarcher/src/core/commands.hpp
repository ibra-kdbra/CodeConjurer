// Everything the program can do without a window. The functions return the exit status.
#pragma once

#include <atomic>
#include <ostream>

#include "core/options.hpp"
#include "core/store.hpp"

namespace marble {

// Set by the signal handlers: long calculations stop then, and the program ends normally.
extern std::atomic<bool> stopRequested;

struct Streams {
    std::ostream& out;
    std::ostream& err;
};

// The level that the options or a replay name. Throws UsageError or TextError.
Level chosenLevel(const Options& options, const Replay* replay);

int listLevels(const Store& store, Streams streams);
int checkLevels(const Options& options, Streams streams);
int calculateReplay(const Options& options, Streams streams);
int renderPicture(const Options& options, Streams streams);

}  // namespace marble
