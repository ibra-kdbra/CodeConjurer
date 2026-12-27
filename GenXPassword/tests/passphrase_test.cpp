#include "passphrase.h"
#include "password.h"
#include "test_sources.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include <gtest/gtest.h>

using namespace genx;

namespace {

std::vector<std::string> wordsOf(const WordList &list)
{
    std::vector<std::string> words;
    for (std::size_t i{ 0 }; i < list.size(); ++i)
        words.emplace_back(list[i]);
    return words;
}

std::string parseError(std::string_view text)
{
    try {
        WordList::parse(text);
    } catch (const WordListError &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST(WordList, BuiltInListIsComplete)
{
    const std::vector<std::string> words{ wordsOf(WordList::builtIn()) };
    ASSERT_EQ(words.size(), 2048U); // 11 bits a word
    EXPECT_EQ(words.front(), "absent");
    EXPECT_EQ(words.back(), "zoom");
    EXPECT_TRUE(std::is_sorted(words.begin(), words.end()));
    EXPECT_EQ(std::set<std::string>(words.begin(), words.end()).size(), words.size());
    for (const std::string &word: words) {
        EXPECT_GE(word.size(), 3U);
        EXPECT_LE(word.size(), 10U);
        EXPECT_EQ(word.find_first_not_of("abcdefghijklmnopqrstuvwxyz"), std::string::npos) << word;
    }
    // Sorted, so a word that is the beginning of another one would stand right before one of them.
    for (std::size_t i{ 1 }; i < words.size(); ++i)
        EXPECT_NE(words[i].compare(0, words[i - 1].size(), words[i - 1]), 0) << words[i - 1] << ' ' << words[i];
}

TEST(WordList, ReadsPlainDiceAndSignedLists)
{
    const std::vector<std::string> expected{ "alpha", "beta", "gr\xC3\xBC\xC3\x9F" };
    EXPECT_EQ(wordsOf(WordList::parse("alpha\nbeta\ngr\xC3\xBC\xC3\x9F\n")), expected);
    EXPECT_EQ(wordsOf(WordList::parse("\xEF\xBB\xBF# my list\r\nalpha\r\n\r\n  beta \r\nalpha\r\ngr\xC3\xBC\xC3\x9F")),
              expected);
    EXPECT_EQ(wordsOf(WordList::parse("11\talpha\n12\tbeta\n13   gr\xC3\xBC\xC3\x9F\n")), expected);
    EXPECT_EQ(wordsOf(WordList::parse("-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA1\n\n11111\talpha\n11112\tbeta\n"
                                      "11113\tgr\xC3\xBC\xC3\x9F\n-----BEGIN PGP SIGNATURE-----\nVersion: 1\n\nabc=\n")),
              expected);
    EXPECT_EQ(wordsOf(WordList::parse("123\n66666\t99\n")), (std::vector<std::string>{ "123", "99" }));
    EXPECT_EQ(WordList::parse("").size(), 0U);
}

TEST(WordList, NamesTheBadLine)
{
    EXPECT_NE(parseError("one\ntwo words\n").find("line 2"), std::string::npos);
    EXPECT_NE(parseError("one\n\n\xFF\xFE\n").find("line 3"), std::string::npos);
    EXPECT_NE(parseError(std::string_view{ "one\0two\n", 8 }).find("line 1"), std::string::npos);
    // C1 control character, no-break space, line separator
    for (const char *const text: { "one\ntw\xC2\x9Bo\n", "one\ntwo\xC2\xA0words\n", "one\ntw\xE2\x80\xA8o\n" })
        EXPECT_NE(parseError(text).find("line 2 holds more than one word"), std::string::npos) << text;
    // Nothing but a zero width space, and what "cat" makes of two files with a byte order mark
    for (const char *const text: { "one\n\xE2\x80\x8B\n", "one\n\xEF\xBB\xBFone\n" })
        EXPECT_NE(parseError(text).find("line 2 holds invisible characters"), std::string::npos) << text;
    // "input" with a soft hyphen, a zero width space, a word joiner and a direction mark looks like "input" without.
    for (const char *const text: { "input\nin\xC2\xADput\n", "input\nin\xE2\x80\x8Bput\n", "input\nin\xE2\x81\xA0put\n",
                                   "input\ninput\xE2\x80\x8E\n" })
        EXPECT_NE(parseError(text).find("line 2 holds invisible characters"), std::string::npos) << text;
    // Inside a word, a zero width non-joiner is ordinary spelling in some languages.
    EXPECT_EQ(WordList::parse("\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xAE\xD9\x88\n").size(), 1U);
    // A file that is no word list at all
    EXPECT_NE(parseError("one\n" + std::string(MAX_WORD_BYTES + 1, 'x')).find("line 2 is too long"), std::string::npos);
    EXPECT_EQ(WordList::parse(std::string(MAX_WORD_BYTES, 'x')).size(), 1U);
}

TEST(PassphraseSampler, IsExactlyUniform)
{
    const WordList list{ WordList::parse("ant\nbee\ncat\n") };
    const PassphraseSampler sampler{ list, { 3, "." } };
    std::map<std::string, int> seen;
    AllChoices choices;
    do {
        ++seen[std::string{ sampler.generate(choices).view() }];
        ASSERT_EQ(choices.denominator(), 27U);
    } while (choices.advance());
    EXPECT_EQ(seen.size(), 27U);
    for (const auto &entry: seen)
        EXPECT_EQ(entry.second, 1);
    EXPECT_EQ(seen.count("cat.ant.ant"), 1U);
    EXPECT_DOUBLE_EQ(sampler.entropyBits(), std::log2(27.0));
    EXPECT_TRUE(sampler.isEntropyExact());
}

TEST(PassphraseSampler, WordsPassChiSquare)
{
    const WordList &list{ WordList::builtIn() };
    const PassphraseSampler sampler{ list, { 1, "-" } };
    std::map<std::string, std::size_t> index;
    for (std::size_t i{ 0 }; i < list.size(); ++i)
        index[std::string{ list[i] }] = i;
    std::vector<std::uint64_t> counts(list.size(), 0);
    SeededSource source{ 77 };
    UniformSampler random{ source };
    for (int i{ 0 }; i < 40960; ++i)
        ++counts[index.at(std::string{ sampler.generate(random).view() })];
    // 2047 degrees of freedom, standard deviation 64.0.
    EXPECT_LT(chiSquare(counts), 2047.0 + 10.0 * 64.0);
    EXPECT_GT(chiSquare(counts), 2047.0 - 10.0 * 64.0);
}

// Counts the different texts by brute force to check what isEntropyExact() promises.
TEST(PassphraseSampler, NoticesWordsThatRunIntoEachOther)
{
    const auto distinct{ [] (const WordList &list, const std::string &separator) {
        const PassphraseSampler sampler{ list, { 2, separator } };
        std::set<std::string> seen;
        std::size_t draws{ 0 };
        AllChoices choices;
        do {
            seen.insert(std::string{ sampler.generate(choices).view() });
            ++draws;
        } while (choices.advance());
        EXPECT_TRUE(!sampler.isEntropyExact() || seen.size() == draws);
        return seen.size() == draws;
    } };

    const WordList overlapping{ WordList::parse("a\nab\nba\nb\n") };
    EXPECT_FALSE(distinct(overlapping, "")); // a + ba == ab + a
    EXPECT_FALSE((PassphraseSampler{ overlapping, { 2, "" } }.isEntropyExact()));
    EXPECT_TRUE(distinct(overlapping, "-"));
    EXPECT_TRUE((PassphraseSampler{ overlapping, { 2, "-" } }.isEntropyExact()));
    EXPECT_TRUE((PassphraseSampler{ overlapping, { 1, "" } }.isEntropyExact()));

    const WordList dashed{ WordList::parse("x\nx-x\n") };
    EXPECT_FALSE(distinct(dashed, "-")); // x + x-x == x-x + x
    EXPECT_FALSE((PassphraseSampler{ dashed, { 2, "-" } }.isEntropyExact()));
    EXPECT_TRUE((PassphraseSampler{ dashed, { 2, " " } }.isEntropyExact()));

    // No built-in word starts another one, so any separator is safe, even none.
    for (const char *const separator: { "", "-", " ", "a" })
        EXPECT_TRUE((PassphraseSampler{ WordList::builtIn(), { 7, separator } }.isEntropyExact())) << separator;
}

TEST(PassphraseSampler, ExplainsImpossibleRequests)
{
    const WordList list{ WordList::parse("ant\nbee\n") }, single{ WordList::parse("ant\nant\n") };
    const auto reasonOf{ [] (const WordList &words, const PassphrasePolicy &policy) {
        try {
            const PassphraseSampler sampler{ words, policy };
        } catch (const PolicyError &error) {
            return error.reason;
        }
        ADD_FAILURE() << "accepted";
        return PolicyError::Reason::NoCharacters;
    } };
    EXPECT_EQ(reasonOf(list, { 0, "-" }), PolicyError::Reason::WordCountOutOfRange);
    EXPECT_EQ(reasonOf(list, { 101, "-" }), PolicyError::Reason::WordCountOutOfRange);
    EXPECT_EQ(reasonOf(single, { 6, "-" }), PolicyError::Reason::NoWords);
    EXPECT_EQ(reasonOf(list, { 6, "\n" }), PolicyError::Reason::BadSeparator);
    EXPECT_EQ(reasonOf(list, { 6, "\xFF" }), PolicyError::Reason::BadSeparator);
    EXPECT_EQ(reasonOf(list, { 6, "\xC2\x9B" }), PolicyError::Reason::BadSeparator); // moves the cursor in a terminal
    EXPECT_EQ(reasonOf(list, { 6, "\xE2\x80\xA8" }), PolicyError::Reason::BadSeparator); // starts a new line
    EXPECT_EQ(reasonOf(list, { 6, std::string(65, '-') }), PolicyError::Reason::BadSeparator);
    // Zero width space, no-break space, soft hyphen, right-to-left override, combining accent: whoever reads the
    // passphrase and types it would type something else.
    for (const char *const separator: { "\xE2\x80\x8B", "\xC2\xA0", "-\xC2\xAD", "\xE2\x80\xAE", "\xCC\x81" })
        EXPECT_EQ(reasonOf(list, { 7, separator }), PolicyError::Reason::BadSeparator) << separator;
    for (const char *const separator: { "", " ", " - ", "\xE2\x82\xAC", "\xF0\x9F\x94\x92" })
        EXPECT_NO_THROW((PassphraseSampler{ list, { 7, separator } })) << separator;
}
