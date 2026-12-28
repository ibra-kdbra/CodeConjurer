#include "term/keys.hpp"

#include <gtest/gtest.h>

#include <random>
#include <vector>

namespace {

using term::Key;
using term::KeyDecoder;

std::vector<Key> keys_of(KeyDecoder& decoder) {
    std::vector<Key> keys;
    while (auto key = decoder.next()) keys.push_back(*key);
    return keys;
}

std::vector<Key> decode(const std::string& bytes) {
    KeyDecoder decoder;
    decoder.feed(bytes);
    if (decoder.patience() >= 0) decoder.give_up();
    return keys_of(decoder);
}

TEST(Keys, SequencesOfDifferentTerminals) {
    const std::pair<const char*, Key::Name> cases[] = {
        {"\x1b[A", Key::Name::up},       {"\x1bOA", Key::Name::up},        {"\x1b[B", Key::Name::down},
        {"\x1b[1;5C", Key::Name::right}, {"\x1b[D", Key::Name::left},      {"\x1b[H", Key::Name::home},
        {"\x1b[1~", Key::Name::home},    {"\x1b[7~", Key::Name::home},     {"\x1bOF", Key::Name::end},
        {"\x1b[4~", Key::Name::end},     {"\x1b[5~", Key::Name::page_up},  {"\x1b[6~", Key::Name::page_down},
        {"\x1b[3~", Key::Name::erase},   {"\x1b[2~", Key::Name::insert},   {"\r", Key::Name::enter},
        {"\n", Key::Name::enter},        {"\t", Key::Name::tab},           {"\x7f", Key::Name::backspace},
        {"\b", Key::Name::backspace},    {"\x1b", Key::Name::escape},
    };
    for (const auto& [bytes, name] : cases) {
        const auto keys = decode(bytes);
        ASSERT_EQ(keys.size(), 1U) << bytes;
        EXPECT_EQ(keys[0].name, name) << bytes;
    }
    for (const auto& [bytes, number] : std::vector<std::pair<std::string, int>>{
             {"\x1bOP", 1}, {"\x1b[11~", 1}, {"\x1b[[A", 1}, {"\x1b[15~", 5}, {"\x1b[17~", 6}, {"\x1b[24~", 12}, {"\x1b[[E", 5}}) {
        const auto keys = decode(bytes);
        ASSERT_EQ(keys.size(), 1U) << bytes;
        EXPECT_EQ(keys[0].name, Key::Name::function);
        EXPECT_EQ(keys[0].number, number);
    }
}

TEST(Keys, CharactersKeepTheirBytes) {
    const auto keys = decode("aß日\xFF\x03");
    ASSERT_EQ(keys.size(), 5U);
    EXPECT_TRUE(keys[0].is('a'));
    EXPECT_EQ(keys[1].text, "ß");
    EXPECT_EQ(keys[2].text, "日");
    EXPECT_EQ(keys[3].text, "\xFF");
    EXPECT_TRUE(keys[4].is_control('c'));
}

TEST(Keys, ASequenceMayArriveInParts) {
    KeyDecoder decoder;
    for (const char byte : std::string("\x1b[5~\xE6\x97\xA5")) decoder.feed(std::string(1, byte));
    const auto keys = keys_of(decoder);
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_EQ(keys[0].name, Key::Name::page_up);
    EXPECT_EQ(keys[1].text, "日");
    EXPECT_EQ(decoder.patience(), -1);
}

TEST(Keys, EscapeIsRecognisedWhenNothingFollows) {
    KeyDecoder decoder;
    decoder.feed("\x1b");
    EXPECT_TRUE(keys_of(decoder).empty());
    EXPECT_GT(decoder.patience(), 0);
    EXPECT_LE(decoder.patience(), 50);
    decoder.give_up();
    const auto keys = keys_of(decoder);
    ASSERT_EQ(keys.size(), 1U);
    EXPECT_EQ(keys[0].name, Key::Name::escape);
}

TEST(Keys, EscapeFollowedByAnotherKeyIsTwoKeys) {
    const auto keys = decode("\x1bq");
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_EQ(keys[0].name, Key::Name::escape);
    EXPECT_TRUE(keys[1].is('q'));
}

TEST(Keys, PastedTextIsOneEvent) {
    KeyDecoder decoder;
    decoder.feed("x\x1b[200~line 1\nq\x1b[A");
    decoder.feed(" end\x1b[20");
    decoder.feed("1~y");
    const auto keys = keys_of(decoder);
    ASSERT_EQ(keys.size(), 3U);
    EXPECT_EQ(keys[1].name, Key::Name::paste);
    EXPECT_EQ(keys[1].text, "line 1\nq\x1b[A end");
    EXPECT_TRUE(keys[2].is('y'));
}

TEST(Keys, APasteWithoutItsEndDoesNotSwallowTheKeyboard) {
    KeyDecoder decoder;
    decoder.feed("\x1b[200~abc");
    ASSERT_GT(decoder.patience(), 0);
    decoder.give_up();
    EXPECT_EQ(decoder.patience(), -1);
    decoder.feed("\x1b");
    ASSERT_GT(decoder.patience(), 0);
    decoder.give_up();
    decoder.feed("q");
    const auto keys = keys_of(decoder);
    ASSERT_EQ(keys.size(), 2U);
    EXPECT_EQ(keys[0].text, "abc");
    EXPECT_TRUE(keys[1].is('q'));
}

// The connection stops for a while in the middle of a pasted text. The rest must not be taken for commands.
TEST(Keys, APasteWithAPauseStaysAPaste) {
    const std::string text = "first\n:delete\ny";
    for (std::size_t pause = 0; pause <= text.size() + 5; ++pause) {
        SCOPED_TRACE(pause);
        const std::string bytes = text + "\x1b[201~";
        KeyDecoder decoder;
        decoder.feed("\x1b[200~" + bytes.substr(0, pause));
        if (decoder.patience() >= 0) decoder.give_up();
        decoder.feed(bytes.substr(pause) + "q");
        const auto keys = keys_of(decoder);
        std::string pasted;
        for (std::size_t index = 0; index + 1 < keys.size(); ++index) {
            ASSERT_EQ(keys[index].name, Key::Name::paste);
            pasted += keys[index].text;
        }
        EXPECT_EQ(pasted, text);
        ASSERT_FALSE(keys.empty());
        EXPECT_TRUE(keys.back().is('q'));
    }
}

TEST(Keys, UnknownSequencesAreIgnoredAsAWhole) {
    const auto keys = decode("\x1b[?1;2c\x1b[99~\x1b[<0;1;1Mq");
    ASSERT_EQ(keys.size(), 1U);
    EXPECT_TRUE(keys[0].is('q'));
}

TEST(Keys, RandomInputAlwaysLeavesTheDecoderUsable) {
    std::mt19937 random(3);
    const std::string pieces[] = {"\x1b", "[", "O", "1", ";", "~", "A", "\xE6", "\x97", "\xFF", "[[", "200~", "201~"};
    for (int round = 0; round < 20000; ++round) {
        KeyDecoder decoder;
        for (int part = 0; part < 8; ++part) {
            std::string bytes = pieces[random() % std::size(pieces)];
            if (random() % 4 == 0) bytes += static_cast<char>(random());
            decoder.feed(bytes);
        }
        for (int attempt = 0; attempt < 4 && decoder.patience() >= 0; ++attempt) decoder.give_up();
        ASSERT_EQ(decoder.patience(), -1);
        // The key Esc, also twice, ends whatever has begun.
        for (int attempt = 0; attempt < 2; ++attempt) {
            decoder.feed("\x1b");
            ASSERT_GT(decoder.patience(), 0);
            decoder.give_up();
        }
        keys_of(decoder);
        decoder.feed("q");
        const auto keys = keys_of(decoder);
        ASSERT_EQ(keys.size(), 1U);
        ASSERT_TRUE(keys[0].is('q'));
    }
}

}  // namespace
