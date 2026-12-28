#include "term/canvas.hpp"

#include <gtest/gtest.h>

#include <random>

#include "support/virtual_terminal.hpp"
#include "term/painter.hpp"
#include "term/text.hpp"

namespace {

using namespace term;

TEST(Canvas, KeepsTextInsideItsBorders) {
    Canvas canvas(2, 5);
    EXPECT_EQ(canvas.write(0, 3, "abc"), 5);
    EXPECT_EQ(canvas.text(0), "   ab");
    canvas.write(7, 0, "x");
    canvas.write(-1, 0, "x");
    canvas.write(0, 9, "x");
    canvas.fill(1, 3, 100, "-");
    EXPECT_EQ(canvas.text(1), "   --");
    canvas.write(1, 0, "abcdef", {}, 2);
    EXPECT_EQ(canvas.text(1), "ab --");
}

TEST(Canvas, NeverShowsHalfOfAWideCharacter) {
    Canvas canvas(1, 6);
    canvas.write(0, 0, "日本語");
    canvas.write(0, 1, "x");
    EXPECT_EQ(canvas.text(0), " x本語");
    canvas.write(0, 2, "y");
    EXPECT_EQ(canvas.text(0), " xy 語");
    canvas.write(0, 5, "日");
    EXPECT_EQ(canvas.text(0), " xy 語");
}

TEST(Canvas, TextFromOutsideIsMadeHarmless) {
    Canvas canvas(1, 20);
    canvas.write(0, 0, "a\x1b[2J\xE2\x80\xAE");
    EXPECT_EQ(canvas.text(0), "a␛[2J<U+202E>");
}

TEST(Canvas, AsciiFormHasOneQuestionMarkPerColumn) {
    Canvas canvas(1, 8);
    canvas.write(0, 0, "aß日z");
    canvas.reduce_to_ascii();
    EXPECT_EQ(canvas.text(0), "a???z");
}

std::string shown_on(const Canvas& canvas, test::VirtualTerminal& terminal) {
    for (int row = 0; row < canvas.rows(); ++row) {
        if (canvas.text(row) != terminal.line(row)) return canvas.text(row) + " | " + terminal.line(row);
    }
    return {};
}

TEST(Painter, TheTerminalShowsThePicture) {
    test::VirtualTerminal terminal(3, 10);
    Painter painter(ColorDepth::basic);
    Canvas canvas(3, 10);
    Style style;
    style.color = Color::red;
    style.bold = true;
    canvas.write(1, 2, "größe", style);
    terminal.feed(painter.show(canvas));
    EXPECT_EQ(terminal.line(1), "  größe");
    EXPECT_EQ(terminal.styled_line(1), "  {1;31}größe{}   ");
    EXPECT_FALSE(terminal.cursor_visible());
    EXPECT_TRUE(terminal.style_is_standard());
}

TEST(Painter, WritesOnlyWhatHasChanged) {
    Painter painter(ColorDepth::none);
    Canvas canvas(24, 80);
    for (int row = 0; row < 24; ++row) canvas.write(row, 0, "some text that stays the same");
    painter.show(canvas);
    EXPECT_EQ(painter.show(canvas), "");
    canvas.write(5, 3, "X");
    EXPECT_EQ(painter.show(canvas), "\x1b[6;4HX");
}

TEST(Painter, ColoursFollowTheTerminal) {
    Style style;
    style.color = Color::orange;
    Canvas canvas(1, 3);
    canvas.write(0, 0, "a", style);
    EXPECT_NE(Painter(ColorDepth::extended).show(canvas).find("38;5;172"), std::string::npos);
    EXPECT_NE(Painter(ColorDepth::basic).show(canvas).find("\x1b[0;33m"), std::string::npos);
    EXPECT_EQ(Painter(ColorDepth::none).show(canvas), "\x1b[0m\x1b[H\x1b[2J\x1b[1;1Ha\x1b[?25l");
}

TEST(Painter, ShowsTheCursorWhereItIsWanted) {
    test::VirtualTerminal terminal(3, 10);
    Painter painter(ColorDepth::none);
    Canvas canvas(3, 10);
    canvas.cursor = Position{2, 4};
    terminal.feed(painter.show(canvas));
    EXPECT_TRUE(terminal.cursor_visible());
    EXPECT_EQ(terminal.cursor_row(), 2);
    EXPECT_EQ(terminal.cursor_column(), 4);
    canvas.cursor = Position{1, 1};
    terminal.feed(painter.show(canvas));
    EXPECT_EQ(terminal.cursor_row(), 1);
    canvas.cursor.reset();
    terminal.feed(painter.show(canvas));
    EXPECT_FALSE(terminal.cursor_visible());
}

TEST(Painter, ChangesLeadToTheSamePictureAsACompleteOne) {
    std::mt19937 random(7);
    const std::string pieces[] = {"a", "bc", "日", "ß", " ", "   ", "e\xCC\x81", "\xF0\x9F\x98\x80", "\n", "\xFF"};
    test::VirtualTerminal terminal(6, 17);
    Painter painter(ColorDepth::basic);
    Canvas canvas(6, 17);
    for (int round = 0; round < 5000; ++round) {
        const int changes = static_cast<int>(random() % 6);
        for (int change = 0; change < changes; ++change) {
            Style style;
            style.color = static_cast<Color>(random() % 8);
            style.reverse = random() % 4 == 0;
            const int row = static_cast<int>(random() % 6);
            const int column = static_cast<int>(random() % 17);
            if (random() % 3 == 0) {
                canvas.fill(row, column, 17, " ");
            } else {
                canvas.write(row, column, pieces[random() % std::size(pieces)], style);
            }
        }
        terminal.feed(painter.show(canvas));
        ASSERT_EQ(shown_on(canvas, terminal), "") << "round " << round;

        test::VirtualTerminal fresh(6, 17);
        fresh.feed(Painter(ColorDepth::basic).show(canvas));
        ASSERT_EQ(terminal.styled_lines(), fresh.styled_lines()) << "round " << round;
        ASSERT_TRUE(terminal.errors().empty()) << terminal.errors().front();
        ASSERT_TRUE(terminal.misplaced().empty()) << terminal.misplaced().front();
    }
}

TEST(Painter, NothingOldRemainsWhereTheTerminalJoinsCharacters) {
    const std::string thumb = "\xF0\x9F\x91\x8D";
    const std::string skin = "\xF0\x9F\x8F\xBD";
    test::VirtualTerminal terminal(1, 12);
    terminal.join_emoji();
    Painter painter(ColorDepth::none);
    Canvas canvas(1, 12);
    canvas.write(0, 0, "abcdefghij|");
    terminal.feed(painter.show(canvas));
    canvas.write(0, 2, thumb + skin);
    terminal.feed(painter.show(canvas));
    EXPECT_EQ(terminal.line(0), "ab" + thumb + skin + "  ghij|");
    canvas.write(0, 0, "abcdefghij|");
    terminal.feed(painter.show(canvas));
    EXPECT_EQ(terminal.line(0), "abcdefghij|");

    std::mt19937 random(8);
    const std::string pieces[] = {"a", "bc", "日", " ", "   ", thumb, skin, thumb + skin, thumb + "\xE2\x80\x8D", thumb + "\xE2\x80\x8D" + thumb,
                                  "\xE2\x99\x82", "e\xCC\x81"};
    for (int round = 0; round < 3000; ++round) {
        canvas.write(0, static_cast<int>(random() % 12), pieces[random() % std::size(pieces)]);
        terminal.feed(painter.show(canvas));
        test::VirtualTerminal fresh(1, 12);
        fresh.join_emoji();
        fresh.feed(Painter(ColorDepth::none).show(canvas));
        ASSERT_EQ(terminal.line(0), fresh.line(0)) << "round " << round;
    }
}

TEST(Painter, ANewSizeClearsTheTerminal) {
    test::VirtualTerminal terminal(3, 10);
    Painter painter(ColorDepth::none);
    terminal.feed(painter.show(Canvas(3, 10)));
    terminal.resize(5, 20);
    Canvas canvas(5, 20);
    canvas.write(4, 19, "x");
    terminal.feed(painter.show(canvas));
    EXPECT_EQ(shown_on(canvas, terminal), "");
}

}  // namespace
