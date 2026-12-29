// The whole program behind one call. app/main.cpp and the examples use it.
#pragma once

#include <functional>

#include "commander.hpp"
#include "look.hpp"

namespace muster {

// What an own game adds.
struct Extras {
    Looks looks;                                // pictures for own kinds of units
    std::function<void(Commander&)> prepare;    // called once before the start: own keys, own units
};

// Reads the options, runs the game or a script and returns the status for main().
int runProgram(int argc, char** argv, const Extras& extras = {});

}  // namespace muster
