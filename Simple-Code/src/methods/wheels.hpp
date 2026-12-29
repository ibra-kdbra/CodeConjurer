// A puzzle with four number wheels.
//
// Each wheel shows a digit from 0 to 9 in a ring, so 9 and 0 are neighbours. One press turns
// one wheel by one place. Some combinations are forbidden. How many presses are needed at
// least from one combination to another?
#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace algo {

constexpr int kCombinations = 10000;

// A combination is the number that the four digits form: 0 to 9999.
using Combination = int;

int digitOf(Combination combination, int wheel);                       // wheel 0 is the left one
Combination turned(Combination combination, int wheel, int direction); // direction is +1 or -1
std::string combinationText(Combination combination);                  // always four digits
// text: four digits; false if it is anything else.
bool parseCombination(const std::string& text, Combination& result);

struct WheelsPuzzle {
    Combination start = 0;
    Combination target = 0;
    std::bitset<kCombinations> forbidden;
};

// What the search is doing, for showing it.
struct WheelsProgress {
    Combination combination; // the one that is looked at
    int presses;             // from the start
    int waiting;             // found, not looked at
    int done;                // looked at, this one included
};

// Combinations of a shortest way, start and target included; empty if there is none.
std::vector<Combination> solveWheels(const WheelsPuzzle& puzzle,
                                     const std::function<void(const WheelsProgress&)>& progress = {});

// Presses that are needed if nothing is forbidden.
int pressesWithoutObstacles(Combination from, Combination to);

} // namespace algo
