#include "round.h"

#include <gtest/gtest.h>

using namespace hangman;

namespace {

Entry entry(const std::string& word) {
    Entry result;
    result.word = word;
    return result;
}

Round newRound(const std::string& word, int maxErrors = 6, bool strictAccents = false) {
    return Round(entry(word), "", {maxErrors, strictAccents, false});
}

std::string shown(const Round& round) {
    std::u32string text;
    for (std::size_t i = 0; i < round.cells().size(); ++i) {
        text += (i == 0 ? U"" : U" ") + (round.isKnown(i) ? round.cells()[i].shown : U"_");
    }
    return encodeUtf8(text);
}

void guessAll(Round& round, const std::u32string& letters) {
    for (char32_t c : letters) {
        round.guessLetter(c);
    }
}

} // namespace

TEST(Round, ShirtStepByStep) {
    Round round = newRound("T-shirt");
    EXPECT_EQ(shown(round), "_ - _ _ _ _ _");
    EXPECT_EQ(round.letterCount(), 6);
    EXPECT_EQ(round.errors(), 0);

    EXPECT_EQ(round.guessLetter(U't'), Guess::Right);
    EXPECT_EQ(shown(round), "T - _ _ _ _ t");
    EXPECT_EQ(round.errors(), 0);

    EXPECT_EQ(round.guessLetter(U'e'), Guess::Wrong);
    EXPECT_EQ(shown(round), "T - _ _ _ _ t");
    EXPECT_EQ(round.errors(), 1);

    EXPECT_EQ(round.guessLetter(U'E'), Guess::Repeated);
    EXPECT_EQ(shown(round), "T - _ _ _ _ t");
    EXPECT_EQ(round.errors(), 1);

    for (char32_t c : std::u32string(U"shi")) {
        EXPECT_EQ(round.guessLetter(c), Guess::Right);
        EXPECT_EQ(round.outcome(), Outcome::Running);
    }
    EXPECT_EQ(round.guessLetter(U'r'), Guess::Right);
    EXPECT_EQ(shown(round), "T - s h i r t");
    EXPECT_EQ(round.outcome(), Outcome::Won);
    EXPECT_EQ(round.errors(), 1);
}

TEST(Round, CaseDoesNotMatter) {
    Round round = newRound("Harbour");
    guessAll(round, U"hARBoU");
    EXPECT_EQ(round.outcome(), Outcome::Won);
    EXPECT_EQ(shown(round), "H a r b o u r");
}

TEST(Round, OneGuessUncoversEveryPlace) {
    Round round = newRound("Mississippi");
    round.guessLetter(U's');
    EXPECT_EQ(shown(round), "_ _ s s _ s s _ _ _ _");
}

TEST(Round, SignsAreVisibleFromTheStart) {
    EXPECT_EQ(shown(newRound("ice cream")), "_ _ _   _ _ _ _ _");
    EXPECT_EQ(shown(newRound("rock'n'roll 2000!")), "_ _ _ _ ' _ ' _ _ _ _   2 0 0 0 !");
    Round round = newRound("route 66");
    guessAll(round, U"route");
    EXPECT_EQ(round.outcome(), Outcome::Won);
}

TEST(Round, SignsCannotBeGuessed) {
    Round round = newRound("T-shirt 2");
    for (char32_t c : std::u32string(U"- 2'\t\n")) {
        EXPECT_EQ(round.guessLetter(c), Guess::Ignored);
    }
    EXPECT_EQ(round.guessLetter(0), Guess::Ignored);
    EXPECT_EQ(round.errors(), 0);
}

TEST(Round, BaseLetterUncoversAccents) {
    Round round = newRound("na\xC3\xAFve Caf\xC3\xA9");
    EXPECT_EQ(round.guessLetter(U'i'), Guess::Right);
    EXPECT_EQ(shown(round), "_ _ \xC3\xAF _ _   _ _ _ _");
    EXPECT_EQ(round.guessLetter(U'ï'), Guess::Repeated) << "the same key in this mode";
    EXPECT_EQ(round.guessLetter(U'É'), Guess::Right);
    EXPECT_EQ(shown(round), "_ _ \xC3\xAF _ e   _ _ _ \xC3\xA9");
}

TEST(Round, StrictAccentsAreLettersOfTheirOwn) {
    Round round = newRound("na\xC3\xAFve", 6, true);
    EXPECT_EQ(round.guessLetter(U'i'), Guess::Wrong);
    EXPECT_EQ(round.guessLetter(U'Ï'), Guess::Right);
    EXPECT_EQ(shown(round), "_ _ \xC3\xAF _ _");
}

TEST(Round, SomeLettersAreNeverReplaced) {
    Round round = newRound("Stra\xC3\x9F" "e");
    EXPECT_EQ(round.guessLetter(U's'), Guess::Right);
    EXPECT_EQ(shown(round), "S _ _ _ _ _");
    EXPECT_EQ(round.guessLetter(U'ß'), Guess::Right);
    EXPECT_EQ(shown(round), "S _ _ _ \xC3\x9F _");
}

TEST(Round, OtherAlphabets) {
    Round greek = newRound("Οδυσσέας");
    guessAll(greek, U"ΟΔΥΣΕΑ");
    EXPECT_EQ(greek.outcome(), Outcome::Won);
    EXPECT_EQ(greek.errors(), 0);
    Round russian = newRound("Ёлка");
    EXPECT_EQ(russian.guessLetter(U'е'), Guess::Wrong);
    guessAll(russian, U"ёЛКА");
    EXPECT_EQ(russian.outcome(), Outcome::Won);
}

TEST(Round, EveryLimitFrom1To26) {
    for (int limit = 1; limit <= 26; ++limit) {
        Round round = newRound("я", limit);
        for (int i = 0; i < limit; ++i) {
            EXPECT_EQ(round.outcome(), Outcome::Running) << limit;
            EXPECT_EQ(round.guessLetter(U'a' + static_cast<char32_t>(i)), Guess::Wrong);
        }
        EXPECT_EQ(round.errors(), limit);
        EXPECT_EQ(round.outcome(), Outcome::Lost) << limit;
        EXPECT_EQ(round.points(), 0);
    }
}

TEST(Round, NothingIsAcceptedAfterTheEnd) {
    Round won = newRound("ab");
    guessAll(won, U"ab");
    Round lost = newRound("ab", 1);
    lost.guessLetter(U'z');
    for (Round* round : {&won, &lost}) {
        const Outcome outcome = round->outcome();
        const int errors = round->errors();
        EXPECT_EQ(round->guessLetter(U'c'), Guess::Ignored);
        EXPECT_EQ(round->guessWord(U"ab"), Guess::Ignored);
        EXPECT_EQ(round->guessWord(U"xy"), Guess::Ignored);
        EXPECT_EQ(round->askForHint(), HintRequest::Ignored);
        round->giveUp();
        EXPECT_FALSE(round->gaveUp());
        EXPECT_EQ(round->outcome(), outcome);
        EXPECT_EQ(round->errors(), errors);
    }
}

TEST(Round, WholeWord) {
    Round round = newRound("T-shirt");
    EXPECT_EQ(round.guessWord(U"shirt"), Guess::Wrong);
    EXPECT_EQ(round.errors(), 1);
    EXPECT_EQ(round.guessWord(U"SHIRT"), Guess::Repeated);
    EXPECT_EQ(round.errors(), 1);
    EXPECT_EQ(round.guessWord(U" -!"), Guess::Ignored);
    EXPECT_EQ(round.guessWord(U""), Guess::Ignored);
    EXPECT_EQ(round.guessWord(U"tshirt"), Guess::Right) << "the hyphen may be left out";
    EXPECT_EQ(round.outcome(), Outcome::Won);
    EXPECT_EQ(shown(round), "T - s h i r t");

    Round last = newRound("ab", 1);
    EXPECT_EQ(last.guessWord(U"abc"), Guess::Wrong);
    EXPECT_EQ(last.outcome(), Outcome::Lost);
}

TEST(Round, WholeWordWithAccents) {
    Round plain = newRound("na\xC3\xAFve");
    EXPECT_EQ(plain.guessWord(U"Naive"), Guess::Right);
    Round strict = newRound("na\xC3\xAFve", 6, true);
    EXPECT_EQ(strict.guessWord(U"naive"), Guess::Wrong);
    EXPECT_EQ(strict.guessWord(U"nai\u0308ve"), Guess::Right) << "the accent may be a separate character";
}

TEST(Round, Points) {
    Round round = newRound("lantern");
    EXPECT_EQ(round.differentLetters(), 6);
    guessAll(round, U"xyLANTER");
    EXPECT_EQ(round.errors(), 2);
    EXPECT_EQ(round.points(), 50);

    Round poor = newRound("ab", 10);
    guessAll(poor, U"cdefgab");
    EXPECT_EQ(poor.outcome(), Outcome::Won);
    EXPECT_EQ(poor.points(), 10) << "20 - 25 is raised to the smallest prize";

    Round running = newRound("ab");
    EXPECT_EQ(running.points(), 0);
}

TEST(Round, HiddenHintCostsOneError) {
    Round round(entry("harbour"), "Ships are safe here", {2, false, true});
    EXPECT_FALSE(round.hintVisible());
    EXPECT_EQ(round.askForHint(), HintRequest::Shown);
    EXPECT_TRUE(round.hintVisible());
    EXPECT_EQ(round.errors(), 1);
    EXPECT_EQ(round.askForHint(), HintRequest::AlreadyVisible);
    EXPECT_EQ(round.errors(), 1);

    Round without(entry("spoon"), "", {2, false, true});
    EXPECT_EQ(without.askForHint(), HintRequest::NoneInList);
    EXPECT_EQ(without.errors(), 0);

    Round last(entry("spoon"), "For soup", {1, false, true});
    EXPECT_EQ(last.askForHint(), HintRequest::Shown);
    EXPECT_EQ(last.outcome(), Outcome::Lost) << "it is an error like any other";
}

TEST(Round, GivingUpLoses) {
    Round round = newRound("ab");
    round.guessLetter(U'a');
    round.giveUp();
    EXPECT_EQ(round.outcome(), Outcome::Lost);
    EXPECT_TRUE(round.gaveUp());
    EXPECT_EQ(round.points(), 0);
    EXPECT_FALSE(round.isKnown(1)) << "so that the picture can mark the missed letters";
}
