#include "round.h"
#include "scratch_directory.h"
#include "unicode.h"
#include "word_list.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <random>
#include <set>

#include <unistd.h>

using namespace hangman;

namespace {

WordList parse(const std::string& text) {
    return parseWordList(text, "list");
}

std::vector<std::string> wordsOf(const WordList& list) {
    std::vector<std::string> words;
    for (const Entry& entry : list.entries) {
        words.push_back(entry.word);
    }
    return words;
}

using Words = std::vector<std::string>;

void expectFault(const std::string& line, const std::string& reason) {
    const WordList list = parse("spoon\n" + line + "\nknife\n");
    EXPECT_EQ(wordsOf(list), (Words{"spoon", "knife"})) << line;
    ASSERT_EQ(list.faultCount, 1u) << line;
    EXPECT_EQ(list.faults[0].line, 2u);
    EXPECT_NE(list.faults[0].reason.find(reason), std::string::npos) << list.faults[0].reason;
}

} // namespace

TEST(WordList, KitchenExample) {
    const WordList list = parse("# kitchen words\n"
                                "Word,Hint\n"
                                "kettle,Water gets hot in it\n"
                                "Kettle,It whistles\n"
                                "\"whisk\",\"For eggs, cream and patience\"\n"
                                "1234,Not a word\n"
                                "spoon\n");
    ASSERT_EQ(wordsOf(list), (Words{"kettle", "whisk", "spoon"}));
    EXPECT_EQ(list.entries[0].hints, (Words{"Water gets hot in it", "It whistles"}));
    EXPECT_EQ(list.entries[1].hints, (Words{"For eggs, cream and patience"}));
    EXPECT_TRUE(list.entries[2].hints.empty());
    EXPECT_EQ(list.merged, 1u);
    EXPECT_EQ(list.faultMessages(), (Words{"list:6: the word has no letter that can be guessed"}));
}

TEST(WordList, TwoFieldsWithoutQuotationMarks) {
    const std::string lines[] = {"Word,Hint", "harbour,Ships are safe here", "lantern,A lamp, that can be carried, too",
                                 "ice cream,Cold"};
    for (const std::string end : {"\n", "\r\n"}) {
        for (bool withHeading : {true, false}) {
            for (bool endAfterLastLine : {true, false}) {
                std::string text;
                for (std::size_t i = withHeading ? 0 : 1; i < 4; ++i) {
                    text += lines[i] + (i < 3 || endAfterLastLine ? end : "");
                }
                const WordList list = parse(text);
                ASSERT_EQ(wordsOf(list), (Words{"harbour", "lantern", "ice cream"}));
                EXPECT_EQ(list.entries[1].hints, (Words{"A lamp, that can be carried, too"}));
                EXPECT_EQ(list.entries[2].hints, (Words{"Cold"}));
                EXPECT_EQ(list.faultCount, 0u);
            }
        }
    }
}

TEST(WordList, HeadingInAnyCaseIsNoWord) {
    for (const char* heading : {"Word,Hint", "WORD,HINT", " word , hint ", "\"Word\",\"Hint\"", "word,hint,category",
                                "Word,Hint,Something"}) {
        EXPECT_EQ(wordsOf(parse(std::string(heading) + "\nspoon,x\n")), (Words{"spoon"})) << heading;
        EXPECT_EQ(wordsOf(parse("\xEF\xBB\xBF" + std::string(heading) + "\nspoon,x\n")), (Words{"spoon"})) << heading;
        EXPECT_EQ(wordsOf(parse("# note\n\n" + std::string(heading) + "\nspoon,x\n")), (Words{"spoon"})) << heading;
    }
    EXPECT_EQ(wordsOf(parse("Word,What you say\n")), (Words{"Word"}));
    EXPECT_EQ(wordsOf(parse("Hint\n")), (Words{"Hint"}));
}

TEST(WordList, BlanksCommentsAndByteOrderMark) {
    const WordList list = parse("\xEF\xBB\xBFspoon \t,  For soup \n\n   \n# fork,no\n  # knife,no\n\tcup\n");
    ASSERT_EQ(wordsOf(list), (Words{"spoon", "cup"}));
    EXPECT_EQ(list.entries[0].hints, (Words{"For soup"}));
    EXPECT_EQ(list.faultCount, 0u);
}

TEST(WordList, QuotedFields) {
    const WordList list = parse("\"harbour\",\"Ships, boats, and ferries\"\n"
                                "\"say \"\"cheese\"\"\" , \"He said \"\"smile\"\"\"\n"
                                "pipe,A 5\" tube\n"
                                "\"rock, paper\",\n");
    ASSERT_EQ(wordsOf(list), (Words{"harbour", "say \"cheese\"", "pipe", "rock, paper"}));
    EXPECT_EQ(list.entries[0].hints, (Words{"Ships, boats, and ferries"}));
    EXPECT_EQ(list.entries[1].hints, (Words{"He said \"smile\""}));
    EXPECT_EQ(list.entries[2].hints, (Words{"A 5\" tube"}));
    EXPECT_TRUE(list.entries[3].hints.empty());
}

TEST(WordList, CategoryOnlyIfTheHeadingNamesIt) {
    const WordList with = parse("Word,Hint,Category\nspoon,For soup,Kitchen\nfork,\"For cake, too\",kitchen\ncat,,Animals\n"
                                "tree\nsaw,Has teeth,\n");
    EXPECT_EQ(with.subjects(), (std::vector<std::pair<std::string, std::size_t>>{{"Kitchen", 2}, {"Animals", 1}}));
    EXPECT_TRUE(with.entries[2].hints.empty());
    EXPECT_EQ(with.entries.size(), 5u);
    EXPECT_EQ(with.faultCount, 0u);

    const WordList without = parse("Word,Hint\nspoon,For soup,Kitchen\n");
    EXPECT_TRUE(without.subjects().empty());
    EXPECT_EQ(without.entries[0].hints, (Words{"For soup,Kitchen"}));

    const WordList tooMany = parse("Word,Hint,Category\nfork,For cake, too,Kitchen\n");
    EXPECT_TRUE(tooMany.entries.empty());
    EXPECT_NE(tooMany.faults.at(0).reason.find("quotation marks"), std::string::npos);
}

TEST(WordList, EqualWordsAreMerged) {
    const WordList list = parse("Word,Hint,Category\nMouse,Likes cheese,Animals\nMOUSE,Likes cheese,Animals\n"
                                "mouse,Has buttons,Office\nmouse\nna\xC3\xAFve,a\nnai\xCC\x88ve,b\nnaive,c\n");
    ASSERT_EQ(wordsOf(list), (Words{"Mouse", "na\xC3\xAFve", "naive"}));
    EXPECT_EQ(list.entries[0].hints, (Words{"Likes cheese", "Has buttons"}));
    EXPECT_EQ(list.entries[0].subjects, (Words{"Animals", "Office"}));
    EXPECT_EQ(list.entries[1].hints, (Words{"a", "b"})) << "the same accent, written in two ways";
    EXPECT_EQ(list.merged, 4u);
}

TEST(WordList, ManyHintsAndCategoriesOfOneWordNeedNoLongTime) {
    std::string text = "Word,Hint,Category\n";
    constexpr int kLines = 30000;
    for (int i = 0; i < kLines; ++i) {
        text += "kettle,Hint number " + std::to_string(i) + ",Category number " + std::to_string(i) + "\n";
    }
    const auto begin = std::chrono::steady_clock::now();
    const WordList list = parse(text);
    const std::chrono::duration<double> time = std::chrono::steady_clock::now() - begin;
    ASSERT_EQ(list.entries.size(), 1u);
    EXPECT_EQ(list.entries[0].hints.size(), kLines);
    EXPECT_EQ(list.entries[0].subjects.size(), kLines);
    EXPECT_LT(time.count(), 10) << "a small part of a second is usual, comparing all with all takes minutes";
}

TEST(WordList, ADamagedHeadingIsReported) {
    const WordList list = parse("Word,Hint,Categ\xF6ry\nspoon,x\n");
    EXPECT_EQ(wordsOf(list), (Words{"spoon"}));
    EXPECT_EQ(list.faultMessages(), (Words{"list:1: the line is not valid UTF-8"}));
}

TEST(WordList, FaultyLinesAreNamedAndSkipped) {
    expectFault("1234,Not a word", "no letter");
    expectFault(",Only a hint", "no letter");
    expectFault("\"\"", "no letter");
    expectFault(std::string(41, 'a'), "more than 40 characters");
    expectFault("cup," + std::string(301, 'a'), "more than 300 characters");
    expectFault("caf\xE9,Latin-1", "UTF-8");
    expectFault("cup,caf\xE9", "UTF-8");
    expectFault("\"cup,no end", "not closed");
    expectFault("cup,\"no end", "not closed");
    expectFault("cup,\"a\" b", "behind a closing quotation mark");
    expectFault("cup,a\x07" "b", "control character");
    expectFault("cup,a\tb", "control character");
    expectFault("cu\x1b[2Jp,x", "control character");
    expectFault(std::string("cu\0p,x", 6), "control character");
    expectFault("cup,\xE2\x80\xAE" "x", "control character");
    expectFault("cup,a\rb", "control character");
    expectFault("cup,\"a\",b", "too many fields");
}

TEST(WordList, LimitsAreInclusive) {
    std::string word;
    std::string hint;
    for (int i = 0; i < 40; ++i) {
        word += "\xC3\xA4";
    }
    for (int i = 0; i < 300; ++i) {
        hint += "\xC3\xB6";
    }
    const WordList list = parse(word + "," + hint);
    ASSERT_EQ(list.entries.size(), 1u) << "the limits count characters, not bytes";
    EXPECT_EQ(list.entries[0].letters, 40);
}

TEST(WordList, AtMostTwentyMessages) {
    std::string text;
    for (int i = 0; i < 57; ++i) {
        text += std::to_string(i) + "\n";
    }
    const WordList list = parse(text);
    EXPECT_EQ(list.faultCount, 57u);
    const auto messages = list.faultMessages();
    ASSERT_EQ(messages.size(), 21u);
    EXPECT_EQ(messages[19].substr(0, 8), "list:20:");
    EXPECT_EQ(messages[20], "list: 37 more faulty lines");
}

TEST(WordList, LongLinesAreSkipped) {
    const WordList list = parse("cup\n" + std::string(limits::kLineBytes + 1, 'x') + "\nfork\n" +
                                std::string(5 * limits::kLineBytes, 'y') + "\nspoon");
    EXPECT_EQ(wordsOf(list), (Words{"cup", "fork", "spoon"}));
    ASSERT_EQ(list.faultCount, 2u);
    EXPECT_EQ(list.faults[0].line, 2u);
    EXPECT_EQ(list.faults[1].line, 4u);
    EXPECT_NE(list.faults[0].reason.find("64 KB"), std::string::npos);
    const WordList comment = parse("#" + std::string(limits::kLineBytes - 1, 'x') + "\ncup");
    EXPECT_EQ(comment.faultCount, 0u) << "exactly the greatest length";
}

TEST(WordList, NumberOfEntriesIsLimited) {
    std::string text;
    const auto wordFor = [](std::size_t number) {
        std::string word;
        for (int i = 0; i < 5; ++i, number /= 26) {
            word += static_cast<char>('a' + number % 26);
        }
        return word;
    };
    for (std::size_t i = 0; i < limits::kEntries; ++i) {
        text += wordFor(i) + ",hint\n";
    }
    const WordList full = parse(text);
    EXPECT_EQ(full.entries.size(), limits::kEntries);
    EXPECT_EQ(full.faultCount, 0u);
    const WordList tooMany = parse(text + "onemore\nandanother\n");
    EXPECT_EQ(tooMany.entries.size(), limits::kEntries);
    ASSERT_EQ(tooMany.faultCount, 1u);
    EXPECT_NE(tooMany.faults[0].reason.find("100000"), std::string::npos);
}

TEST(WordList, SizeIsLimited) {
    std::size_t delivered = 0;
    const ByteSource endless = [&](char* buffer, std::size_t size) {
        std::fill(buffer, buffer + size, '\0');
        delivered += size;
        return size;
    };
    const WordList list = readWordList(endless, "zero");
    EXPECT_TRUE(list.entries.empty());
    EXPECT_EQ(list.faultCount, 2u) << "one line that is too long, and the size";
    EXPECT_LE(delivered, limits::kFileBytes + 1);
}

TEST(WordList, EverythingBeforeTheGreatestSizeCounts) {
    // Comments fill the list, so that the word behind them ends exactly at the limit.
    std::string text = "cup\n";
    const std::string filler = "#" + std::string(1022, '-') + "\n";
    const std::string last = "spoon\n";
    while (text.size() + filler.size() + last.size() < limits::kFileBytes) {
        text += filler;
    }
    text += "#" + std::string(limits::kFileBytes - text.size() - last.size() - 2, '-') + "\n" + last;
    ASSERT_EQ(text.size(), limits::kFileBytes);
    // A pipe delivers less than what is asked for, so the limit lies inside a piece.
    const auto readInPieces = [](std::string_view rest) {
        const ByteSource pipe = [&rest](char* buffer, std::size_t size) {
            const std::size_t count = rest.copy(buffer, std::min<std::size_t>(size, 50000));
            rest.remove_prefix(count);
            return count;
        };
        return readWordList(pipe, "pipe");
    };
    const WordList full = readInPieces(text);
    EXPECT_EQ(wordsOf(full), (Words{"cup", "spoon"}));
    EXPECT_EQ(full.faultCount, 0u);
    const WordList tooLong = readInPieces(text + "fork\n");
    EXPECT_EQ(wordsOf(tooLong), (Words{"cup", "spoon"}));
    ASSERT_EQ(tooLong.faultCount, 1u);
    EXPECT_EQ(tooLong.faults[0].line, static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) + 1);
}

TEST(WordList, SmallPiecesGiveTheSameResult) {
    const std::string text = "Word,Hint\r\nkettle,Water\r\n\"whisk\",\"a, b\"\r\n99\r\nspoon";
    for (std::size_t piece = 1; piece < 9; ++piece) {
        std::string_view rest = text;
        const WordList list = readWordList(
            [&](char* buffer, std::size_t size) {
                const std::size_t count = rest.copy(buffer, std::min(size, piece));
                rest.remove_prefix(count);
                return count;
            },
            "list");
        EXPECT_EQ(wordsOf(list), (Words{"kettle", "whisk", "spoon"})) << piece;
        EXPECT_EQ(list.faults.at(0).line, 4u);
    }
}

TEST(WordList, RandomBytesDoNoHarm) {
    std::mt19937 random(7);
    for (int round = 0; round < 300; ++round) {
        std::string text(random() % 2000, ' ');
        for (char& c : text) {
            // Half of the bytes are signs with a meaning, so that the parser gets further than the first check.
            c = random() % 2 != 0 ? "\",\n\r#a\xC3\xA4 "[random() % 9] : static_cast<char>(random() % 256);
        }
        const WordList list = parse(text);
        for (const Entry& entry : list.entries) {
            EXPECT_GT(entry.letters, 0);
            EXPECT_TRUE(decodeUtf8(entry.word));
            EXPECT_LE(splitCells(*decodeUtf8(entry.word)).size(), limits::kWordCharacters);
        }
        EXPECT_LE(list.faultMessages().size(), limits::kReportedFaults + 1);
    }
}

TEST(WordListFile, EmptyAndSingleLine) {
    const ScratchDirectory scratch;
    EXPECT_TRUE(loadWordList(scratch.write("empty.csv", "")).entries.empty());
    EXPECT_TRUE(loadWordList(scratch.write("heading.csv", "Word,Hint\n")).entries.empty());
    EXPECT_EQ(wordsOf(loadWordList(scratch.write("one.csv", "harbour"))), (Words{"harbour"}));
}

TEST(WordListFile, UnreadableFilesAreReportedWithTheirName) {
    const ScratchDirectory scratch;
    const auto reasonFor = [](const std::string& path) -> std::string {
        try {
            loadWordList(path);
        } catch (const UnreadableList& error) {
            return error.what();
        }
        return "no error";
    };
    EXPECT_EQ(reasonFor(scratch.path("missing.csv")), scratch.path("missing.csv") + ": No such file or directory");
    EXPECT_EQ(reasonFor(scratch.path()), scratch.path() + ": Is a directory");
    if (geteuid() != 0) { // root may read everything
        const std::string locked = scratch.write("locked.csv", "harbour");
        std::filesystem::permissions(locked, std::filesystem::perms::none);
        EXPECT_EQ(reasonFor(locked), locked + ": Permission denied");
    }
}

TEST(WordListFile, DeviceWithoutEnd) {
    const WordList list = loadWordList("/dev/zero");
    EXPECT_TRUE(list.entries.empty());
    EXPECT_GT(list.faultCount, 0u);
}

TEST(Selection, CategoryAndLength) {
    const WordList list = parse("Word,Hint,Category\nspoon,,Kitchen\nT-shirt,,Clothes\nfork,,KITCHEN\nice cream,,Kitchen\n");
    EXPECT_TRUE(hasSubject(list, "kitchen"));
    EXPECT_FALSE(hasSubject(list, "garden"));
    const auto count = [&](const std::string& subject, int shortest, int longest) {
        return selectEntries(list, {subject, shortest, longest}).size();
    };
    EXPECT_EQ(count("", 1, 40), 4u);
    EXPECT_EQ(count("kitchen", 1, 40), 3u);
    EXPECT_EQ(count("", 6, 6), 1u) << "a hyphen is no letter";
    EXPECT_EQ(count("", 8, 40), 1u) << "a blank is no letter";
    EXPECT_EQ(count("clothes", 7, 40), 0u);
}

TEST(BuiltInList, IsCompleteAndPlayable) {
    const WordList list = builtInWordList();
    EXPECT_EQ(list.faultCount, 0u) << testing::PrintToString(list.faultMessages());
    EXPECT_EQ(list.merged, 0u);
    EXPECT_GE(list.entries.size(), 150u);
    EXPECT_GE(list.subjects().size(), 5u);
    for (const Entry& entry : list.entries) {
        EXPECT_GE(entry.letters, 4) << entry.word;
        EXPECT_EQ(entry.subjects.size(), 1u) << entry.word;
        ASSERT_EQ(entry.hints.size(), 1u) << entry.word;
        const std::u32string hint = foldCase(*decodeUtf8(entry.hints[0]));
        EXPECT_EQ(hint.find(foldCase(*decodeUtf8(entry.word))), std::u32string::npos) << entry.word;

        Round round(entry, entry.hints[0], {1, false, false});
        for (char32_t c = U'a'; c <= U'z'; ++c) {
            if (round.isInWord(c)) {
                round.guessLetter(c);
            }
        }
        EXPECT_EQ(round.outcome(), Outcome::Won) << entry.word;
    }
}
