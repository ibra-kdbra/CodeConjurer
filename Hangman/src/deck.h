// The order in which the words come.
#pragma once

#include "dice.h"

#include <cstddef>
#include <unordered_set>
#include <vector>

namespace hangman {

// Deals the numbers 0 to size - 1 in random passes. A pass contains every number exactly once, and no number comes
// twice in a row unless it is the only one.
class Deck {
public:
    explicit Deck(std::size_t size) : size_(size) {}

    std::size_t next(Dice& dice);

    // Cards that are to come again early: every second one at the beginning of the next pass is one of them.
    void bringForward(std::size_t card) { early_.insert(card); }

private:
    void shuffle(Dice& dice);

    std::size_t size_;
    std::vector<std::size_t> pass_; // the rest of the present pass, the next card is the last element
    std::unordered_set<std::size_t> early_;
    std::size_t previous_ = static_cast<std::size_t>(-1);
};

} // namespace hangman
