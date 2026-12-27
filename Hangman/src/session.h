// A game over many rounds: which word comes next, and what happens with the result. The window and the terminal
// both play through this class.
#pragma once

#include "deck.h"
#include "round.h"
#include "statistics.h"

#include <string>
#include <vector>

namespace hangman {

class Session {
public:
    struct Settings {
        Rules rules;
        std::uint64_t seed = 0;
        bool repeatLostWords = true;
        // Whether words that were lost in an earlier game come early. This makes the order depend on the saved
        // statistics, so it is left out when the player asks for a fixed order.
        bool useOpenWords = true;
    };

    // `entries` must not be empty.
    Session(std::vector<Entry> entries, const Settings& settings, StatisticsFile& statistics);

    void nextRound();

    const Round& round() const { return round_; }
    std::size_t roundNumber() const { return roundNumber_; }
    const std::vector<Entry>& entries() const { return entries_; }

    Guess guessLetter(char32_t typed);
    Guess guessWord(std::u32string_view typed);
    HintRequest askForHint();
    void giveUp();

    // Over all games, and since the start of the program.
    const Statistics& total() const { return statistics_.statistics(); }
    const Statistics& today() const { return today_; }

    // The keys that are needed for some word of the list, sorted. Plain a to z are included if any of them is.
    const std::vector<char32_t>& keys() const { return keys_; }

private:
    Round deal();
    void settle();
    void collectKeys(bool strictAccents);

    std::vector<Entry> entries_;
    Settings settings_;
    StatisticsFile& statistics_;
    Statistics today_;
    Dice dice_;
    Deck deck_;
    std::vector<char32_t> keys_;
    std::size_t card_ = 0;
    std::size_t roundNumber_ = 0;
    Round round_;
    bool settled_ = false;
};

} // namespace hangman
