#include "deck.h"

#include <algorithm>
#include <utility>

namespace hangman {

std::size_t Deck::next(Dice& dice) {
    if (pass_.empty()) {
        shuffle(dice);
    }
    previous_ = pass_.back();
    pass_.pop_back();
    return previous_;
}

void Deck::shuffle(Dice& dice) {
    std::vector<std::size_t> early;
    std::vector<std::size_t> others;
    for (std::size_t card = 0; card < size_; ++card) {
        (early_.count(card) != 0 ? early : others).push_back(card);
    }
    early_.clear();
    const auto mix = [&dice](std::vector<std::size_t>& cards) {
        for (std::size_t left = cards.size(); left > 1; --left) {
            std::swap(cards[left - 1], cards[dice.below(left)]);
        }
    };
    mix(early);
    mix(others);

    while (!early.empty() || !others.empty()) {
        for (auto* cards : {&others, &early}) {
            if (!cards->empty()) {
                pass_.push_back(cards->back());
                cards->pop_back();
            }
        }
    }
    if (pass_.size() > 1 && pass_.front() == previous_) {
        std::swap(pass_[0], pass_[1]);
    }
    std::reverse(pass_.begin(), pass_.end());
}

} // namespace hangman
