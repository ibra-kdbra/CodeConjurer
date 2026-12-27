#include "regauto/alphabet.hpp"

#include <gtest/gtest.h>

#include <map>
#include <random>

#include "regauto/error.hpp"

using namespace regauto;

TEST(Alphabet, WithoutDistinctionsThereIsOneClass) {
    const Alphabet alphabet(SymbolSet::all());
    ASSERT_EQ(alphabet.size(), 1u);
    EXPECT_EQ(alphabet.label(0), "any");
    EXPECT_EQ(alphabet.find(0x10FFFF), 0u);
    EXPECT_FALSE(alphabet.find(0xD800));
}

TEST(Alphabet, ClassesAreOrderedByTheirSmallestSymbol) {
    const Alphabet alphabet(SymbolSet::all(), {SymbolSet::parse("c-z"), SymbolSet::parse("a"), SymbolSet::parse("m")});
    ASSERT_EQ(alphabet.size(), 4u);
    EXPECT_EQ(alphabet.label(0), "any other");
    EXPECT_EQ(alphabet.label(1), "a");
    EXPECT_EQ(alphabet.label(2), "[c-ln-z]");
    EXPECT_EQ(alphabet.label(3), "m");
    EXPECT_EQ(alphabet.representative(0), U'!');
    EXPECT_EQ(alphabet.find(U'b'), 0u);
}

TEST(Alphabet, SmallAlphabetsAreSpelledOut) {
    const Alphabet alphabet(SymbolSet::parse("a-e"), {SymbolSet::parse("b")});
    ASSERT_EQ(alphabet.size(), 2u);
    EXPECT_EQ(alphabet.label(0), "[ac-e]");
    EXPECT_FALSE(alphabet.find(U'f'));
}

TEST(Alphabet, NeedsASymbol) {
    try {
        Alphabet alphabet{SymbolSet()};
        ADD_FAILURE();
    } catch (const Error& error) {
        EXPECT_EQ(error.kind(), ErrorKind::empty_alphabet);
    }
}

// The construction combines sets in pairs. This compares it with the definition: two symbols share a class exactly if
// they are members of the same sets.
TEST(Alphabet, AgreesWithTheDefinitionOnRandomSets) {
    std::mt19937 random(2);
    for (int round = 0; round < 500; ++round) {
        const auto random_set = [&] {
            std::vector<SymbolRange> ranges;
            for (unsigned i = random() % 4; i > 0; --i) {
                const char32_t first = 0x70 + random() % 60; // crosses the end of the table for ASCII
                ranges.push_back({first, first + static_cast<char32_t>(random() % 20)});
            }
            return SymbolSet(ranges);
        };
        const SymbolSet symbols = random_set() | SymbolSet(U'~');
        std::vector<SymbolSet> sets;
        for (unsigned i = random() % 7; i > 0; --i) sets.push_back(random_set());
        const Alphabet alphabet(symbols, sets);

        std::map<std::vector<bool>, ClassId> expected;
        for (char32_t symbol = 0; symbol < 250; ++symbol) {
            const std::optional<ClassId> found = alphabet.find(symbol);
            ASSERT_EQ(found.has_value(), symbols.contains(symbol));
            if (!found) continue;
            std::vector<bool> member_of;
            for (const SymbolSet& set : sets) member_of.push_back(set.contains(symbol));
            // New combinations have to appear with ascending numbers.
            const auto entry = expected.emplace(member_of, static_cast<ClassId>(expected.size())).first;
            ASSERT_EQ(*found, entry->second);
            ASSERT_TRUE(alphabet[*found].contains(symbol));
        }
        ASSERT_EQ(alphabet.size(), expected.size());

        for (const SymbolSet& set : sets) {
            SymbolSet joined;
            for (const auto& [first, last] : alphabet.classes_of(set))
                for (ClassId id = first; id < last; ++id) joined = joined | alphabet[id];
            ASSERT_EQ(joined, set & symbols);
        }
    }
}

TEST(Alphabet, MergingJoinsClasses) {
    const Alphabet alphabet(SymbolSet::parse("a-d"), {SymbolSet(U'a'), SymbolSet(U'b'), SymbolSet(U'c')});
    ASSERT_EQ(alphabet.size(), 4u);
    const Alphabet merged = alphabet.merged({7, 5, 7, 5});
    ASSERT_EQ(merged.size(), 2u);
    EXPECT_EQ(merged[0], SymbolSet::parse("ac"));
    EXPECT_EQ(merged[1], SymbolSet::parse("bd"));
    EXPECT_EQ(merged.find(U'd'), 1u);
}
