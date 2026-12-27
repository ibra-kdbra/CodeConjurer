#include "gallows.h"
#include "layout.h"
#include "letters.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <set>

using namespace hangman;

namespace {

constexpr Color kWhite{255, 255, 255};
constexpr Color kBlack{0, 0, 0};

int darkPixels(const Canvas& canvas) {
    int count = 0;
    for (std::size_t i = 0; i < canvas.pixels().size(); i += 4) {
        count += canvas.pixels()[i] < 128 ? 1 : 0;
    }
    return count;
}

std::vector<std::uint8_t> picturePixels(const std::vector<PictureStroke>& strokes) {
    Canvas canvas(220, 260);
    drawPicture(canvas, {0, 0, 220, 260}, strokes);
    return canvas.pixels();
}

bool isInside(const Box& inner, const Box& outer) {
    constexpr float kRounding = 0.75f;
    return inner.x >= outer.x - kRounding && inner.y >= outer.y - kRounding &&
           inner.right() <= outer.right() + kRounding && inner.bottom() <= outer.bottom() + kRounding;
}

} // namespace

TEST(Canvas, ShapesCoverWhatTheyShould) {
    Canvas canvas(40, 30);
    canvas.clear(kWhite);
    EXPECT_EQ(darkPixels(canvas), 0);
    canvas.box({10, 5, 20, 10}, kBlack);
    EXPECT_EQ(darkPixels(canvas), 200);
    EXPECT_EQ(canvas.at(9, 5).red, 255);
    EXPECT_EQ(canvas.at(10, 5).red, 0);
    EXPECT_EQ(canvas.at(29, 14).red, 0);
    EXPECT_EQ(canvas.at(30, 14).red, 255);
    canvas.clear(kWhite);
    canvas.disc({20, 15}, 10, kBlack);
    EXPECT_NEAR(darkPixels(canvas), 314, 12);
    canvas.clear(kWhite);
    canvas.line({5, 15}, {35, 15}, 4, kBlack);
    EXPECT_NEAR(darkPixels(canvas), 30 * 4 + 12, 6);
    canvas.clear(kWhite);
    canvas.frame({5, 5, 20, 20}, 2, kBlack);
    EXPECT_EQ(darkPixels(canvas), 400 - 256);
}

TEST(Canvas, DrawingOutsideIsHarmless) {
    Canvas canvas(10, 10);
    canvas.clear(kWhite);
    canvas.box({-50, -50, 20, 20}, kBlack);
    canvas.box({50, 50, 1e9f, 20}, kBlack);
    canvas.disc({-3, 500}, 2, kBlack);
    canvas.path({}, 3, kBlack);
    EXPECT_EQ(darkPixels(canvas), 0);
    canvas.line({-1e6f, 5}, {1e6f, 5}, 2, kBlack);
    EXPECT_EQ(darkPixels(canvas), 20);
    EXPECT_EQ(Canvas(0, -5).width(), 1);
}

TEST(Gallows, EveryErrorAddsSomethingForEveryLimit) {
    const auto empty = picturePixels(hangingPicture(0, 6));
    const auto complete = picturePixels(hangingPicture(6, 6));
    for (int limit = 1; limit <= 26; ++limit) {
        std::set<std::vector<std::uint8_t>> pictures;
        for (int errors = 0; errors <= limit; ++errors) {
            pictures.insert(picturePixels(hangingPicture(errors, limit)));
        }
        EXPECT_EQ(pictures.size(), static_cast<std::size_t>(limit) + 1) << limit;
        EXPECT_EQ(picturePixels(hangingPicture(0, limit)), empty);
        EXPECT_EQ(picturePixels(hangingPicture(limit, limit)), complete);
    }
}

TEST(Gallows, StartsEmptyAndGrowsPartByPart) {
    const auto figureStrokes = [](int errors) {
        int count = 0;
        for (const PictureStroke& stroke : hangingPicture(errors, 6)) {
            count += stroke.part == PictureStroke::Part::Figure ? 1 : 0;
        }
        return count;
    };
    for (int errors = 0; errors <= 6; ++errors) {
        EXPECT_EQ(figureStrokes(errors), errors);
    }
    EXPECT_GE(hangingPicture(0, 6).size(), 4u) << "the gallows itself";
}

TEST(Gallows, TheFaceComesWithTheLastErrorOnly) {
    const auto hasFace = [](const std::vector<PictureStroke>& strokes) {
        return std::any_of(strokes.begin(), strokes.end(),
                           [](const PictureStroke& stroke) { return stroke.part == PictureStroke::Part::Face; });
    };
    for (int limit = 1; limit <= 26; ++limit) {
        for (int errors = 0; errors <= limit; ++errors) {
            EXPECT_EQ(hasFace(hangingPicture(errors, limit)), errors == limit) << errors << " of " << limit;
        }
    }
}

TEST(Gallows, WinHasItsOwnPicture) {
    const auto free = picturePixels(freePicture());
    for (int errors = 0; errors <= 6; ++errors) {
        EXPECT_NE(free, picturePixels(hangingPicture(errors, 6)));
    }
}

TEST(Gallows, StaysInItsField) {
    for (const auto& strokes : {freePicture(), hangingPicture(6, 6)}) {
        for (const PictureStroke& stroke : strokes) {
            for (const Point& p : stroke.points) {
                EXPECT_TRUE(p.x > 2 && p.x < kPictureWidth - 2 && p.y > 2 && p.y < kPictureHeight - 2);
            }
        }
    }
}

TEST(Font, CoversTheEuropeanAlphabets) {
    const auto expectRange = [](char32_t first, char32_t last) {
        for (char32_t c = first; c <= last; ++c) {
            if (!isControl(c) && !isIgnorable(c)) {
                EXPECT_TRUE(hasGlyph(c)) << std::hex << static_cast<unsigned>(c);
            }
        }
    };
    expectRange(0x20, 0x7E);
    expectRange(0xA0, 0x17F);
    expectRange(0x1EA0, 0x1EF9);
    for (char32_t c = 0x386; c <= 0x44F; ++c) {
        if (isLetter(c) && (c <= 0x3CE || c >= 0x400)) {
            EXPECT_TRUE(hasGlyph(c)) << std::hex << static_cast<unsigned>(c);
        }
    }
    EXPECT_FALSE(hasGlyph(U'漢'));
}

TEST(Font, UnknownCharactersAreVisible) {
    Canvas canvas(60, 60);
    canvas.clear(kWhite);
    drawText(canvas, U"漢", {10, 40}, 20, kBlack);
    EXPECT_GT(darkPixels(canvas), 60);
    EXPECT_GT(textWidth(U"漢", 20), 5);
}

TEST(Font, NoTwoLettersLookTheSame) {
    std::map<std::vector<std::uint8_t>, char32_t> seen;
    std::u32string all;
    for (char32_t c = 0x21; c <= 0x17F; ++c) {
        // The soft hyphen and the blanks are invisible, and Đ is drawn like Ð.
        if (c != 0xAD && !isControl(c) && c != 0xA0 && c != U'Đ') {
            all += c;
        }
    }
    for (char32_t c : all) {
        Canvas canvas(90, 90);
        canvas.clear(kWhite);
        drawText(canvas, std::u32string(1, c), {15, 60}, 36, kBlack);
        EXPECT_GT(darkPixels(canvas), 10) << std::hex << static_cast<unsigned>(c);
        const auto [other, isNew] = seen.emplace(canvas.pixels(), c);
        EXPECT_TRUE(isNew) << std::hex << static_cast<unsigned>(c) << " looks like " << static_cast<unsigned>(other->second);
    }
}

TEST(Font, LettersStayBetweenTheirLines) {
    for (char32_t c = 0x21; c <= 0x1EF9; ++c) {
        if (c == 0x250) {
            c = 0x386;
        } else if (c == 0x460) {
            c = 0x1EA0;
        }
        if (!hasGlyph(c) || isCombiningMark(c)) {
            continue;
        }
        const std::u32string text(1, c);
        const Box ink = inkBox(text, {100, 100}, 28);
        EXPECT_GE(ink.y, 100 - 28 * kAbove) << encodeUtf8(text);
        EXPECT_LE(ink.bottom(), 100 + 28 * kBelow) << encodeUtf8(text);
        EXPECT_GE(ink.x, 99) << encodeUtf8(text);
        EXPECT_LE(ink.right(), 101 + textWidth(text, 28)) << encodeUtf8(text);
    }
}

TEST(Wrapping, BreaksBetweenWords) {
    const float width = textWidth(U"one two", 10) + 0.01f;
    EXPECT_EQ(wrapText(U"one two one two  one", width, 10),
              (std::vector<std::u32string>{U"one two", U"one two", U"one"}));
    EXPECT_TRUE(wrapText(U"", width, 10).empty());
    EXPECT_TRUE(wrapText(U"   ", width, 10).empty());
}

TEST(Wrapping, BreaksWordsThatAreTooLong) {
    const std::u32string word(100, U'm');
    std::u32string joined;
    for (const std::u32string& line : wrapText(word, 200, 10)) {
        EXPECT_LE(textWidth(line, 10), 200);
        joined += line;
    }
    EXPECT_EQ(joined, word);
}

namespace {

std::u32string sample(std::size_t length, std::size_t wordLength, char32_t letter) {
    std::u32string text;
    for (std::size_t i = 0; i < length; ++i) {
        text += i % (wordLength + 1) == wordLength && i + 1 < length ? U' ' : letter;
    }
    return text;
}

void checkLayout(const ScreenText& text, int width, int height, float smallestHint, float smallestWord) {
    const Layout layout = arrange(text, width, height);
    const Box window{0, 0, static_cast<float>(width), static_cast<float>(height)};

    std::vector<std::pair<std::string, Box>> parts = {
        {"counters", layout.counters.box}, {"source", layout.source.box},   {"word", layout.word},
        {"count", layout.count.box},       {"hint", layout.hint.box},       {"message", layout.message.box},
        {"picture", layout.picture},       {"key area", layout.keyArea},
    };
    for (const TextBlock& button : layout.buttons) {
        parts.emplace_back("button", button.box);
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        EXPECT_TRUE(isInside(parts[i].second, window)) << parts[i].first;
        EXPECT_GT(parts[i].second.width, 0) << parts[i].first;
        EXPECT_GT(parts[i].second.height, 0) << parts[i].first;
        for (std::size_t k = 0; k < i; ++k) {
            EXPECT_FALSE(parts[i].second.overlaps(parts[k].second)) << parts[i].first << " and " << parts[k].first;
        }
    }

    ASSERT_EQ(layout.cells.size(), text.cells.size());
    EXPECT_GE(layout.wordSize, smallestWord);
    for (std::size_t i = 0; i < text.cells.size(); ++i) {
        const Box& cell = layout.cells[i];
        EXPECT_TRUE(isInside(cell, layout.word));
        if (text.cells[i].shown == U" ") {
            continue;
        }
        const float base = cell.y + kCellBase * layout.wordSize;
        const std::u32string& shown = text.cells[i].shown;
        const float x = cell.centre().x - textWidth(shown, layout.wordSize) / 2;
        EXPECT_TRUE(isInside(inkBox(shown, {x, base}, layout.wordSize), cell)) << encodeUtf8(shown);
        for (std::size_t k = 0; k < i; ++k) {
            EXPECT_FALSE(cell.shrunk(0.01f).overlaps(layout.cells[k].shrunk(0.01f)));
        }
    }

    EXPECT_GE(layout.hint.size, smallestHint);
    std::u32string hint;
    for (const TextLine& line : layout.hint.lines) {
        hint += (hint.empty() ? U"" : U" ") + line.text;
    }
    const auto withoutBlanks = [](std::u32string all) {
        all.erase(std::remove(all.begin(), all.end(), U' '), all.end());
        return all;
    };
    EXPECT_EQ(withoutBlanks(hint), withoutBlanks(text.hint)) << "nothing is left out";
    if (text.hint.find(U'e') != std::u32string::npos) {
        EXPECT_EQ(hint, text.hint) << "no word of ordinary letters is broken";
    }
    std::vector<TextBlock> blocks = {layout.counters, layout.source, layout.count, layout.hint, layout.message};
    blocks.insert(blocks.end(), layout.panel.begin(), layout.panel.end());
    blocks.insert(blocks.end(), layout.buttons.begin(), layout.buttons.end());
    for (const TextBlock& block : blocks) {
        for (const TextLine& line : block.lines) {
            EXPECT_TRUE(isInside(inkBox(line.text, line.start, block.size), block.box)) << encodeUtf8(line.text);
        }
    }

    EXPECT_EQ(layout.keys.size(), text.panel.empty() ? text.keys.size() : 0);
    for (std::size_t i = 0; i < layout.keys.size(); ++i) {
        EXPECT_TRUE(isInside(layout.keys[i], layout.keyArea));
        EXPECT_GE(layout.keys[i].width, 12);
        for (std::size_t k = 0; k < i; ++k) {
            EXPECT_FALSE(layout.keys[i].overlaps(layout.keys[k]));
        }
    }
    for (std::size_t i = 0; i < layout.panel.size(); ++i) {
        EXPECT_TRUE(isInside(layout.panel[i].box, layout.keyArea));
        for (std::size_t k = 0; k < i; ++k) {
            EXPECT_FALSE(layout.panel[i].box.shrunk(0.01f).overlaps(layout.panel[k].box.shrunk(0.01f)));
        }
    }
}

} // namespace

TEST(Layout, NothingOverlapsAndNothingLeavesTheWindow) {
    ScreenText text;
    text.counters = U"Won 1234   Lost 1234   Series 123   Best 1234   Points 1234567";
    text.source = U"Words: …mebody/.config/hangman/words.csv, and more";
    text.count = U"40 letters, 25 of 26 errors";
    text.message = U"“" + std::u32string(60, U'W') + U"” was already guessed.";
    text.buttons = {U"Tab Whole word", U"F2 Show hint", U"F3 Give up", U"F4 Sound off", U"F1 Help"};
    for (const auto& [width, height] : {std::pair{640, 480}, {1080, 820}, {1920, 1080}, {800, 1280}, {3000, 480}}) {
        for (const char32_t letter : {U'e', U'W', U'Ậ'}) {
            for (std::size_t letters : {1u, 12u, 40u}) {
                for (std::size_t wordLength : {40u, 9u}) {
                    for (std::size_t characters : {0u, 60u, 300u}) {
                        for (std::size_t keys : {26u, 33u, 60u}) {
                            SCOPED_TRACE(testing::Message() << width << "x" << height << " word " << letters << "/"
                                                            << wordLength << " hint " << characters << " keys " << keys);
                            text.cells = splitCells(sample(letters, wordLength, letter));
                            text.hint = sample(characters, wordLength, letter);
                            text.keys.assign(keys, U'w');
                            text.panel.clear();
                            const float unit = std::min(static_cast<float>(width) / 640, static_cast<float>(height) / 480);
                            const float hint = (letter == U'e' ? 7.5f : 5.5f) * unit;
                            checkLayout(text, width, height, hint, 11 * unit);
                            text.panel = {{U"You win!", 1.5f, PanelRow::Tone::Good},
                                          {sample(60, wordLength, letter), 1, PanelRow::Tone::Input}};
                            checkLayout(text, width, height, hint, 11 * unit);
                        }
                    }
                }
            }
        }
    }
}

TEST(Layout, TextInAFrameDoesNotTouchIt) {
    ScreenText text;
    text.cells = splitCells(U"harbour");
    text.panel = {{U"Type the whole word", 1, PanelRow::Tone::Normal},
                  {std::u32string(60, U'W') + U"|", 1.6f, PanelRow::Tone::Input}};
    for (const auto& [width, height] : {std::pair{640, 480}, {1080, 820}, {800, 1280}}) {
        const TextBlock line = arrange(text, width, height).panel.at(1);
        ASSERT_EQ(line.lines.size(), 1u);
        const Box ink = inkBox(line.lines[0].text, line.lines[0].start, line.size);
        EXPECT_GE(ink.x - line.box.x, 5);
        EXPECT_GE(line.box.right() - ink.right(), 5);
    }
}

TEST(Layout, ThePictureHasTheSizeOfTheWindowWithinLimits) {
    using Size = std::pair<int, int>;
    EXPECT_EQ(pictureSize(1080, 820), Size(1080, 820));
    EXPECT_EQ(pictureSize(640, 480), Size(640, 480));
    EXPECT_EQ(pictureSize(7680, 4320), Size(7680, 4320));
    EXPECT_EQ(pictureSize(320, 240), Size(640, 480)) << "made smaller as a whole";
    EXPECT_EQ(pictureSize(320, 480), Size(640, 960));
    // Without a limit the first one would need more than a gigabyte.
    for (const auto& [width, height] : {Size{1, 1000}, {1000, 1}, {0, 0}, {40, 5000}, {16384, 2}}) {
        const Size size = pictureSize(width, height);
        EXPECT_GE(size.first, kSmallestWidth);
        EXPECT_GE(size.second, kSmallestHeight);
        EXPECT_LE(size.first, std::max(width, 4096));
        EXPECT_LE(size.second, std::max(height, 4096));
    }
}

TEST(Layout, BlanksAreClearlySeparated) {
    ScreenText text;
    text.cells = splitCells(U"harbour");
    const Layout layout = arrange(text, 1080, 820);
    for (std::size_t i = 1; i < layout.cells.size(); ++i) {
        const float distance = layout.cells[i].x - layout.cells[i - 1].x;
        EXPECT_GE(distance - 0.96f * layout.wordSize - penThickness(layout.wordSize), 0.2f * layout.wordSize);
    }
}

TEST(Layout, LongWordsAreBrokenAtBlanks) {
    ScreenText text;
    text.cells = splitCells(U"as slow as a tortoise in the summer heat");
    const Layout layout = arrange(text, 640, 480);
    std::set<float> lines;
    for (std::size_t i = 0; i < text.cells.size(); ++i) {
        if (text.cells[i].shown != U" ") {
            lines.insert(layout.cells[i].y);
            if (i > 0 && text.cells[i - 1].shown != U" ") {
                EXPECT_EQ(layout.cells[i].y, layout.cells[i - 1].y) << "inside a word at " << i;
            }
        }
    }
    EXPECT_GT(lines.size(), 1u);
}
