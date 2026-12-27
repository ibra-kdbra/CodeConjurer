// The rules of one round.
#pragma once

#include "unicode.h"
#include "word_list.h"

#include <string>
#include <string_view>
#include <vector>

namespace hangman {

struct Rules {
    int maxErrors = 6;
    bool strictAccents = false;
    bool hideHint = false;
};

enum class Outcome { Running, Won, Lost };

enum class Guess {
    Right,
    Wrong,
    Repeated, // was tried before, costs nothing
    Ignored,  // no letter, or the round is over
};

enum class HintRequest {
    Shown,
    AlreadyVisible,
    NoneInList,
    Ignored, // the round is over
};

class Round {
public:
    // `hint` is one of the hints of the entry, or empty.
    Round(const Entry& entry, std::string hint, const Rules& rules);

    Guess guessLetter(char32_t typed);

    // The whole word. Only letters are compared, so blanks and hyphens may be left out.
    Guess guessWord(std::u32string_view typed);

    // Uncovers a hidden hint for the price of one error.
    HintRequest askForHint();

    void giveUp();

    Outcome outcome() const { return outcome_; }
    bool gaveUp() const { return gaveUp_; }
    int errors() const { return errors_; }
    int maxErrors() const { return rules_.maxErrors; }

    const std::string& word() const { return word_; }
    const std::vector<Cell>& cells() const { return cells_; }
    int letterCount() const { return letterCount_; }
    // A cell is known if it was guessed, or if there is nothing to guess about it.
    bool isKnown(std::size_t cell) const;

    const std::string& hint() const { return hint_; }
    bool hintVisible() const { return hintVisible_; }

    // Letters in the order of their guesses, in the form that keyFor() gives.
    const std::u32string& guessed() const { return guessed_; }
    bool wasGuessed(char32_t key) const { return guessed_.find(key) != std::u32string::npos; }
    bool isInWord(char32_t key) const;
    char32_t keyFor(char32_t letter) const;

    int differentLetters() const { return differentLetters_; }
    int points() const;

private:
    void chargeError();
    std::u32string keysOf(const std::vector<Cell>& cells) const;

    Rules rules_;
    std::string word_;
    std::string hint_;
    std::vector<Cell> cells_;
    std::u32string keys_; // what has to be typed, letter by letter
    int letterCount_ = 0;
    int differentLetters_ = 0;
    std::u32string guessed_;
    std::vector<std::u32string> wrongWords_;
    int errors_ = 0;
    bool hintVisible_ = true;
    bool wordSolved_ = false;
    bool gaveUp_ = false;
    Outcome outcome_ = Outcome::Running;
};

// The key for a letter of a word: folded, and without its accent unless accents count.
char32_t guessKey(char32_t letter, bool strictAccents);

} // namespace hangman
