#include "unicode.h"

#include <gtest/gtest.h>

using namespace hangman;

TEST(Utf8, DecodesAllLengths) {
    EXPECT_EQ(decodeUtf8("a\xC3\xAF\xE2\x82\xAC\xF0\x9F\x99\x82"), U"aï€\U0001F642");
    EXPECT_EQ(decodeUtf8(""), U"");
}

TEST(Utf8, RefusesWhatTheStandardForbids) {
    const char* const bad[] = {
        "\x80",             // continuation without a start
        "\xC3",             // cut off
        "\xE2\x82",         // cut off
        "\xF0\x9F\x99",     // cut off
        "\xC0\xAF",         // two bytes for a character that needs one
        "\xE0\x80\xAF",     // three bytes for a character that needs one
        "\xF0\x80\x80\xAF", // four bytes for a character that needs one
        "\xED\xA0\x80",     // half of a surrogate pair
        "\xF4\x90\x80\x80", // above U+10FFFF
        "\xF5\x80\x80\x80", "\xFF", "\xC3(",
    };
    for (const char* bytes : bad) {
        EXPECT_FALSE(decodeUtf8(bytes)) << testing::PrintToString(bytes);
    }
}

TEST(Utf8, EncodingIsTheInverseOfDecoding) {
    for (char32_t c : {0x1u, 0x7Fu, 0x80u, 0x7FFu, 0x800u, 0xD7FFu, 0xE000u, 0xFFFFu, 0x10000u, 0x10FFFFu}) {
        const std::u32string text(1, c);
        EXPECT_EQ(decodeUtf8(encodeUtf8(text)), text) << static_cast<unsigned>(c);
    }
}

TEST(Letters, FoldingFollowsTheUnicodeStandard) {
    EXPECT_EQ(foldCase(U"HARBOUR Ünal ÇÉÎÐÞ ŁŠŸ"), U"harbour ünal çéîðþ łšÿ");
    EXPECT_EQ(foldCase(U"ΣΑΣ σας ΆΏ"), U"σασ σασ άώ");
    EXPECT_EQ(foldCase(U"ЖЁЇҐ"), U"жёїґ");
    EXPECT_EQ(foldCase(U'ẞ'), U'ß');
    EXPECT_EQ(foldCase(U'×'), U'×');
    EXPECT_EQ(foldCase(U'İ'), U'İ') << "has only a Turkish and a full folding";
}

// The number was calculated from CaseFolding.txt of Unicode 15 with another program: FNV-1a over the code points of
// each letter and of its folded form, four bytes each with the lowest first.
TEST(Letters, FoldingTableIsComplete) {
    std::uint64_t hash = 0xcbf29ce484222325;
    int count = 0;
    for (char32_t c = 0; c <= 0x10FFFF; ++c) {
        const char32_t folded = foldCase(c);
        if (folded == c) {
            continue;
        }
        ++count;
        EXPECT_TRUE(isLetter(c));
        EXPECT_TRUE(isLetter(folded));
        EXPECT_EQ(foldCase(folded), folded);
        for (char32_t value : {c, folded}) {
            for (int shift = 0; shift < 32; shift += 8) {
                hash = (hash ^ ((value >> shift) & 0xFF)) * 0x100000001b3;
            }
        }
    }
    EXPECT_EQ(count, 1411);
    EXPECT_EQ(hash, 0x222ffc5ad518ba7eu);
}

TEST(Letters, SignsAreNoLetters) {
    for (char32_t c : std::u32string(U" -'09.,!\"×÷ªº€…漢₪")) {
        EXPECT_FALSE(isLetter(c)) << static_cast<unsigned>(c);
    }
    EXPECT_FALSE(isLetter(0x0301));
    EXPECT_FALSE(isLetter(0x2160)) << "a Roman numeral is no letter";
    // The last ones have no capital, so the case folding does not name them.
    for (char32_t c : std::u32string(U"azAZßæøÿΩωЯяıĸŉǰẖΐΰ")) {
        EXPECT_TRUE(isLetter(c)) << static_cast<unsigned>(c);
    }
}

TEST(Letters, CapitalsAreTheUsualOnes) {
    const std::u32string small = U"azéßæþœšžμσяіø";
    const std::u32string capital = U"AZÉẞÆÞŒŠŽΜΣЯІØ";
    for (std::size_t i = 0; i < small.size(); ++i) {
        EXPECT_EQ(capitalOf(small[i]), capital[i]) << i;
    }
    EXPECT_EQ(capitalOf(U'ı'), U'ı');
}

TEST(Accents, EveryAccentOfLatin1AndExtendedAIsKnown) {
    const std::u32string accented = U"ÀÁÂÃÄÅÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝàáâãäåçèéêëìíîïñòóôõöùúûüýÿ"
                                    U"ĀāĂăĄąĆćĈĉĊċČčĎďĒēĔĕĖėĘęĚěĜĝĞğĠġĢģĤĥĨĩĪīĬĭĮįİĴĵĶķĹĺĻļĽľŃńŅņŇňŌōŎŏŐő"
                                    U"ŔŕŖŗŘřŚśŜŝŞşŠšŢţŤťŨũŪūŬŭŮůŰűŲųŴŵŶŷŸŹźŻżŽž";
    const std::u32string plain = U"aaaaaaceeeeiiiinooooouuuuyaaaaaaceeeeiiiinooooouuuuyy"
                                 U"aaaaaaccccccccddeeeeeeeeeegggggggghhiiiiiiiiijjkkllllllnnnnnnoooooo"
                                 U"rrrrrrssssssssttttuuuuuuuuuuuuwwyyyzzzzzz";
    ASSERT_EQ(accented.size(), plain.size());
    for (std::size_t i = 0; i < accented.size(); ++i) {
        EXPECT_EQ(plainLetter(accented[i]), plain[i]) << encodeUtf8(accented.substr(i, 1));
    }
}

TEST(Accents, SomeLettersOnlyLookAccented) {
    for (char32_t c : std::u32string(U"ßæøþðđħłŋœŧıйёї")) {
        EXPECT_EQ(plainLetter(c), c) << static_cast<unsigned>(c);
    }
    EXPECT_EQ(plainLetter(U'Ǽ'), U'æ');
    EXPECT_EQ(plainLetter(U'ế'), U'e') << "two accents";
    EXPECT_EQ(plainLetter(U'ΐ'), U'ι');
}

TEST(Accents, SeparateMarksAreJoined) {
    EXPECT_EQ(composeAccents(U"nai\u0308ve"), U"naïve");
    EXPECT_EQ(composeAccents(U"e\u0302\u0301"), U"ế");
    EXPECT_EQ(composeAccents(U"\u0301e"), U"\u0301e");
    EXPECT_EQ(composeAccents(U"x\u0301y"), U"x\u0301y") << "there is no single character for it";
}

TEST(Cells, MarksStayWithTheirLetter) {
    const std::vector<Cell> cells = splitCells(U"T-x\u0301 5");
    ASSERT_EQ(cells.size(), 5u);
    EXPECT_EQ(cells[0].letter, U't');
    EXPECT_EQ(cells[1].letter, 0u);
    EXPECT_EQ(cells[2].shown, U"x\u0301");
    EXPECT_EQ(cells[2].letter, U'x');
    EXPECT_EQ(cells[3].letter, 0u);
    EXPECT_EQ(cells[4].shown, U"5");
}

TEST(Printable, NothingCanControlTheTerminal) {
    EXPECT_EQ(printable("a\x1b[31mb\n"), "a?[31mb?");
    EXPECT_EQ(printable("na\xC3\xAFve"), "na\xC3\xAFve");
    EXPECT_EQ(printable("\xFF\x1b x"), "?? x");
    EXPECT_EQ(printable("\xE2\x80\xAE"), "?") << "changes the writing direction";
}
