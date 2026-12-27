#include "round.h"

#include <algorithm>
#include <set>

namespace hangman {

char32_t guessKey(char32_t letter, bool strictAccents) {
    return strictAccents ? foldCase(letter) : plainLetter(letter);
}

Round::Round(const Entry& entry, std::string hint, const Rules& rules)
    : rules_(rules), word_(entry.word), hint_(std::move(hint)),
      cells_(splitCells(decodeUtf8(entry.word).value_or(U""))), keys_(keysOf(cells_)),
      letterCount_(static_cast<int>(keys_.size())),
      differentLetters_(static_cast<int>(std::set<char32_t>(keys_.begin(), keys_.end()).size())),
      hintVisible_(!rules.hideHint) {}

char32_t Round::keyFor(char32_t letter) const {
    return guessKey(letter, rules_.strictAccents);
}

std::u32string Round::keysOf(const std::vector<Cell>& cells) const {
    std::u32string keys;
    for (const Cell& cell : cells) {
        if (cell.letter != 0) {
            keys += keyFor(cell.letter);
        }
    }
    return keys;
}

bool Round::isInWord(char32_t key) const {
    return keys_.find(key) != std::u32string::npos;
}

bool Round::isKnown(std::size_t cell) const {
    const char32_t letter = cells_[cell].letter;
    return letter == 0 || wordSolved_ || wasGuessed(keyFor(letter));
}

void Round::chargeError() {
    ++errors_;
    if (errors_ >= rules_.maxErrors) {
        outcome_ = Outcome::Lost;
    }
}

Guess Round::guessLetter(char32_t typed) {
    if (outcome_ != Outcome::Running || !isLetter(typed)) {
        return Guess::Ignored;
    }
    const char32_t key = keyFor(typed);
    if (wasGuessed(key)) {
        return Guess::Repeated;
    }
    guessed_ += key;
    if (!isInWord(key)) {
        chargeError();
        return Guess::Wrong;
    }
    if (std::all_of(keys_.begin(), keys_.end(), [this](char32_t other) { return wasGuessed(other); })) {
        outcome_ = Outcome::Won;
    }
    return Guess::Right;
}

Guess Round::guessWord(std::u32string_view typed) {
    const std::u32string keys = keysOf(splitCells(typed));
    if (outcome_ != Outcome::Running || keys.empty()) {
        return Guess::Ignored;
    }
    if (keys == keys_) {
        wordSolved_ = true;
        outcome_ = Outcome::Won;
        return Guess::Right;
    }
    if (std::find(wrongWords_.begin(), wrongWords_.end(), keys) != wrongWords_.end()) {
        return Guess::Repeated;
    }
    wrongWords_.push_back(keys);
    chargeError();
    return Guess::Wrong;
}

HintRequest Round::askForHint() {
    if (outcome_ != Outcome::Running) {
        return HintRequest::Ignored;
    }
    if (hint_.empty()) {
        return HintRequest::NoneInList;
    }
    if (hintVisible_) {
        return HintRequest::AlreadyVisible;
    }
    hintVisible_ = true;
    chargeError();
    return HintRequest::Shown;
}

void Round::giveUp() {
    if (outcome_ == Outcome::Running) {
        gaveUp_ = true;
        outcome_ = Outcome::Lost;
    }
}

int Round::points() const {
    if (outcome_ != Outcome::Won) {
        return 0;
    }
    return std::max(10, 10 * differentLetters_ - 5 * errors_);
}

} // namespace hangman
