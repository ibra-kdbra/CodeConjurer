// Four wheels (A*).
//
// Idea: the 10000 combinations are the nodes of a graph, and each has eight neighbours: four
// wheels, two directions. Asked is a shortest way that avoids the forbidden nodes.
//
// The search takes the combination with the smallest sum of the presses so far and an
// estimate of the presses that are still needed. The estimate adds for each wheel the shorter
// way round the ring. It is never too large, because one press moves one wheel by one place.
//
// Along a way this sum never gets smaller. So the queue is a row of lists, one for each sum,
// which are emptied one after the other, and no heap is needed.
//
// Time and memory O(combinations).
#include "methods/wheels.hpp"

#include <algorithm>

namespace algo {
namespace {

constexpr std::array<int, 4> kPlaceValue{1000, 100, 10, 1};

int ringDistance(int a, int b) {
    const int direct = a > b ? a - b : b - a;
    return std::min(direct, 10 - direct);
}

} // namespace

int digitOf(Combination combination, int wheel) { return combination / kPlaceValue[static_cast<std::size_t>(wheel)] % 10; }

Combination turned(Combination combination, int wheel, int direction) {
    const int digit = digitOf(combination, wheel);
    const int next = (digit + direction + 10) % 10;
    return combination + (next - digit) * kPlaceValue[static_cast<std::size_t>(wheel)];
}

std::string combinationText(Combination combination) {
    std::string text;
    for (int wheel = 0; wheel < 4; ++wheel) text += static_cast<char>('0' + digitOf(combination, wheel));
    return text;
}

bool parseCombination(const std::string& text, Combination& result) {
    if (text.size() != 4) return false;
    Combination value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    result = value;
    return true;
}

int pressesWithoutObstacles(Combination from, Combination to) {
    int sum = 0;
    for (int wheel = 0; wheel < 4; ++wheel) sum += ringDistance(digitOf(from, wheel), digitOf(to, wheel));
    return sum;
}

std::vector<Combination> solveWheels(const WheelsPuzzle& puzzle,
                                     const std::function<void(const WheelsProgress&)>& progress) {
    if (puzzle.forbidden[static_cast<std::size_t>(puzzle.start)] ||
        puzzle.forbidden[static_cast<std::size_t>(puzzle.target)])
        return {};

    const auto index = [](Combination c) { return static_cast<std::size_t>(c); };
    std::vector<int> presses(kCombinations, -1);
    std::vector<Combination> before(kCombinations, -1);
    std::vector<bool> done(kCombinations, false);
    std::vector<std::vector<Combination>> queue; // by presses + estimate
    int waiting = 0;
    int doneCount = 0;

    const auto offer = [&](Combination combination, int count, Combination from) {
        if (puzzle.forbidden[index(combination)]) return;
        int& known = presses[index(combination)];
        if (known >= 0 && known <= count) return;
        if (known < 0) ++waiting;
        known = count;
        before[index(combination)] = from;
        const std::size_t sum = static_cast<std::size_t>(count + pressesWithoutObstacles(combination, puzzle.target));
        if (queue.size() <= sum) queue.resize(sum + 1);
        queue[sum].push_back(combination);
    };

    offer(puzzle.start, 0, -1);
    for (std::size_t sum = 0; sum < queue.size(); ++sum) {
        while (!queue[sum].empty()) {
            const Combination current = queue[sum].back();
            queue[sum].pop_back();
            if (done[index(current)]) continue;
            done[index(current)] = true;
            --waiting;
            ++doneCount;
            if (progress) progress({current, presses[index(current)], waiting, doneCount});
            if (current == puzzle.target) {
                std::vector<Combination> way;
                for (Combination c = current; c >= 0; c = before[index(c)]) way.push_back(c);
                std::reverse(way.begin(), way.end());
                return way;
            }
            for (int wheel = 0; wheel < 4; ++wheel) {
                offer(turned(current, wheel, 1), presses[index(current)] + 1, current);
                offer(turned(current, wheel, -1), presses[index(current)] + 1, current);
            }
        }
    }
    return {};
}

} // namespace algo
