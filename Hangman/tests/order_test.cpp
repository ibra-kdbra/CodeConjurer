#include "deck.h"
#include "session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <set>

using namespace hangman;

namespace {

std::vector<std::size_t> deal(std::size_t size, std::uint64_t seed, std::size_t count) {
    Dice dice(seed);
    Deck deck(size);
    std::vector<std::size_t> cards;
    for (std::size_t i = 0; i < count; ++i) {
        cards.push_back(deck.next(dice));
    }
    return cards;
}

std::vector<Entry> entries(const std::vector<std::string>& words) {
    std::vector<Entry> result;
    for (const std::string& word : words) {
        Entry entry;
        entry.word = word;
        result.push_back(entry);
    }
    return result;
}

} // namespace

TEST(Dice, StaysInRangeAndReachesEverything) {
    Dice dice(1);
    std::vector<int> counts(7, 0);
    for (int i = 0; i < 7000; ++i) {
        ++counts.at(dice.below(7));
    }
    for (int count : counts) {
        EXPECT_NEAR(count, 1000, 150);
    }
    EXPECT_EQ(dice.below(1), 0u);
}

TEST(Deck, EveryWordOncePerPass) {
    for (std::size_t size : {1u, 2u, 3u, 10u, 200u}) {
        for (std::uint64_t seed = 0; seed < 20; ++seed) {
            const auto cards = deal(size, seed, 3 * size);
            for (std::size_t pass = 0; pass < 3; ++pass) {
                const auto start = cards.begin() + static_cast<std::ptrdiff_t>(pass * size);
                EXPECT_EQ(std::set<std::size_t>(start, start + static_cast<std::ptrdiff_t>(size)).size(), size);
            }
        }
    }
}

TEST(Deck, NoWordTwiceInARow) {
    for (std::size_t size : {2u, 3u, 5u}) {
        for (std::uint64_t seed = 0; seed < 200; ++seed) {
            const auto cards = deal(size, seed, 10 * size);
            EXPECT_EQ(std::adjacent_find(cards.begin(), cards.end()), cards.end()) << size << " " << seed;
        }
    }
}

TEST(Deck, FixedOrderForAFixedSeed) {
    EXPECT_EQ(deal(10, 42, 20), (std::vector<std::size_t>{6, 5, 2, 4, 8, 3, 0, 9, 7, 1, 7, 9, 6, 3, 4, 5, 0, 8, 2, 1}));
}

TEST(Deck, DifferentSeedsGiveDifferentOrders) {
    std::set<std::vector<std::size_t>> orders;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        orders.insert(deal(30, seed, 30));
    }
    EXPECT_EQ(orders.size(), 50u);
    EXPECT_NE(Dice::freshSeed(), Dice::freshSeed());
}

TEST(Deck, CardsCanComeEarlyWithoutBreakingThePass) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        Dice dice(seed);
        Deck deck(20);
        std::vector<std::size_t> last;
        for (int i = 0; i < 20; ++i) {
            last.push_back(deck.next(dice));
        }
        deck.bringForward(3);
        deck.bringForward(8);
        std::vector<std::size_t> cards;
        for (int i = 0; i < 20; ++i) {
            cards.push_back(deck.next(dice));
        }
        EXPECT_LT(std::find(cards.begin(), cards.end(), 3u) - cards.begin(), 4);
        EXPECT_LT(std::find(cards.begin(), cards.end(), 8u) - cards.begin(), 4);
        EXPECT_EQ(std::set<std::size_t>(cards.begin(), cards.end()).size(), 20u);
        EXPECT_NE(cards.front(), last.back());
    }
}

TEST(Session, EveryRoundStartsClean) {
    StatisticsFile none("");
    Session session(entries({"harbour", "lantern", "kettle"}), {}, none);
    for (int i = 0; i < 6; ++i) {
        const Round& round = session.round();
        EXPECT_EQ(session.roundNumber(), static_cast<std::size_t>(i + 1));
        EXPECT_EQ(round.outcome(), Outcome::Running);
        EXPECT_EQ(round.errors(), 0);
        EXPECT_TRUE(round.guessed().empty());
        for (std::size_t cell = 0; cell < round.cells().size(); ++cell) {
            EXPECT_FALSE(round.isKnown(cell));
        }
        session.guessLetter(U'e');
        session.guessLetter(U'q');
        i % 2 == 0 ? session.giveUp() : static_cast<void>(session.guessWord(*decodeUtf8(session.round().word())));
        session.nextRound();
    }
    EXPECT_EQ(session.total().won, 3u);
    EXPECT_EQ(session.total().lost, 3u);
}

TEST(Session, ARoundIsCountedOnce) {
    StatisticsFile none("");
    Session session(entries({"ab"}), {}, none);
    session.guessLetter(U'a');
    session.guessLetter(U'b');
    session.guessLetter(U'c');
    session.giveUp();
    session.askForHint();
    EXPECT_EQ(session.total().won, 1u);
    EXPECT_EQ(session.total().lost, 0u);
    EXPECT_EQ(session.total().points, 20u);
    EXPECT_EQ(session.today(), session.total());
}

TEST(Session, LostWordsComeEarlierInTheNextPass) {
    std::vector<std::string> words;
    for (char c = 'a'; c <= 'z'; ++c) {
        words.push_back(std::string(4, c));
    }
    for (bool repeat : {true, false}) {
        int early = 0;
        for (std::uint64_t seed = 0; seed < 40; ++seed) {
            StatisticsFile none("");
            Session::Settings settings;
            settings.seed = seed;
            settings.repeatLostWords = repeat;
            Session session(entries(words), settings, none);
            for (int i = 0; i < 26; ++i, session.nextRound()) {
                session.round().word() == "kkkk" ? session.giveUp() : static_cast<void>(session.guessLetter(session.round().cells()[0].letter));
            }
            for (int i = 0; i < 2; ++i, session.nextRound()) {
                early += session.round().word() == "kkkk" ? 1 : 0;
            }
        }
        if (repeat) {
            EXPECT_EQ(early, 40);
        } else {
            EXPECT_LT(early, 15);
        }
    }
}

TEST(Session, WordsFromAnEarlierGameComeFirstUnlessTheOrderIsFixed) {
    std::vector<std::string> words;
    for (char c = 'a'; c <= 'z'; ++c) {
        words.push_back(std::string(4, c));
    }
    StatisticsFile memory("");
    memory.record("mmmm", false, 0);
    Session::Settings settings;
    settings.seed = 9;
    Session open(entries(words), settings, memory);
    open.nextRound();
    EXPECT_EQ(open.round().word(), "mmmm");

    StatisticsFile none("");
    settings.useOpenWords = false;
    Session fixed(entries(words), settings, memory);
    Session plain(entries(words), settings, none);
    for (int i = 0; i < 26; ++i) {
        EXPECT_EQ(fixed.round().word(), plain.round().word());
        fixed.nextRound();
        plain.nextRound();
    }
}

TEST(Session, AllHintsOfAMergedWordAreUsed) {
    Entry entry;
    entry.word = "kettle";
    entry.hints = {"Water gets hot in it", "It whistles"};
    StatisticsFile none("");
    Session session({entry}, {}, none);
    std::set<std::string> seen;
    for (int i = 0; i < 40; ++i, session.nextRound()) {
        seen.insert(session.round().hint());
    }
    EXPECT_EQ(seen.size(), 2u);
}

TEST(Session, KeysCoverTheWholeList) {
    StatisticsFile none("");
    const auto keysOf = [&](const std::vector<std::string>& words, bool strict) {
        Session::Settings settings;
        settings.rules.strictAccents = strict;
        const auto keys = Session(entries(words), settings, none).keys();
        return encodeUtf8(std::u32string(keys.begin(), keys.end()));
    };
    EXPECT_EQ(keysOf({"cab"}, false), "abcdefghijklmnopqrstuvwxyz");
    EXPECT_EQ(keysOf({"na\xC3\xAFve"}, false), "abcdefghijklmnopqrstuvwxyz");
    EXPECT_EQ(keysOf({"na\xC3\xAFve"}, true), "abcdefghijklmnopqrstuvwxyz\xC3\xAF");
    EXPECT_EQ(keysOf({"Ёлка"}, false), "аклё");
}
