#include "session.h"

#include "unicode.h"

#include <set>
#include <unordered_set>
#include <utility>

namespace hangman {

Session::Session(std::vector<Entry> entries, const Settings& settings, StatisticsFile& statistics)
    : entries_(std::move(entries)), settings_(settings), statistics_(statistics), dice_(settings.seed),
      deck_(entries_.size()), round_(Entry{}, {}, settings.rules) {
    if (settings_.repeatLostWords && settings_.useOpenWords) {
        const auto& open = total().openWords;
        const std::unordered_set<std::string> words(open.begin(), open.end());
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            if (words.count(entries_[i].word) != 0) {
                deck_.bringForward(i);
            }
        }
    }
    collectKeys(settings_.rules.strictAccents);
    nextRound();
}

void Session::collectKeys(bool strictAccents) {
    std::set<char32_t> found;
    for (const Entry& entry : entries_) {
        for (const Cell& cell : splitCells(decodeUtf8(entry.word).value_or(U""))) {
            if (cell.letter != 0) {
                found.insert(guessKey(cell.letter, strictAccents));
            }
        }
    }
    // A keyboard with only some of the Latin letters would tell which ones never occur.
    const auto firstLatin = found.lower_bound(U'a');
    if (firstLatin != found.end() && *firstLatin <= U'z') {
        for (char32_t c = U'a'; c <= U'z'; ++c) {
            found.insert(c);
        }
    }
    keys_.assign(found.begin(), found.end());
}

Round Session::deal() {
    card_ = deck_.next(dice_);
    const Entry& entry = entries_[card_];
    std::string hint;
    if (!entry.hints.empty()) {
        hint = entry.hints[entry.hints.size() == 1 ? 0 : dice_.below(entry.hints.size())];
    }
    return Round(entry, std::move(hint), settings_.rules);
}

void Session::nextRound() {
    round_ = deal();
    ++roundNumber_;
    settled_ = false;
}

void Session::settle() {
    if (settled_ || round_.outcome() == Outcome::Running) {
        return;
    }
    settled_ = true;
    const bool isWon = round_.outcome() == Outcome::Won;
    if (!isWon && settings_.repeatLostWords) {
        deck_.bringForward(card_);
    }
    today_.add(round_.word(), isWon, round_.points());
    statistics_.record(round_.word(), isWon, round_.points());
}

Guess Session::guessLetter(char32_t typed) {
    const Guess result = round_.guessLetter(typed);
    settle();
    return result;
}

Guess Session::guessWord(std::u32string_view typed) {
    const Guess result = round_.guessWord(typed);
    settle();
    return result;
}

HintRequest Session::askForHint() {
    const HintRequest result = round_.askForHint();
    settle();
    return result;
}

void Session::giveUp() {
    round_.giveUp();
    settle();
}

} // namespace hangman
