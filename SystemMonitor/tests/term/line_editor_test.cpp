#include "term/line_editor.hpp"

#include <gtest/gtest.h>

#include <random>

#include "term/text.hpp"

namespace {

using term::Key;
using term::LineEditor;

Key named(Key::Name name) { return Key{name, {}, 0}; }
Key typed(const std::string& text) { return Key{Key::Name::character, text, 0}; }
Key control(char letter) { return Key{Key::Name::control, std::string(1, letter), 0}; }

TEST(LineEditor, EditsWholeCharacters) {
    LineEditor line("aé日");
    line.handle(named(Key::Name::left));
    line.handle(named(Key::Name::backspace));
    EXPECT_EQ(line.text(), "a日");
    line.handle(typed("ß"));
    EXPECT_EQ(line.text(), "aß日");
    line.handle(named(Key::Name::erase));
    EXPECT_EQ(line.text(), "aß");
    line.handle(named(Key::Name::home));
    line.handle(named(Key::Name::backspace));
    line.handle(named(Key::Name::left));
    line.handle(typed("x"));
    line.handle(named(Key::Name::right));
    line.handle(typed("y"));
    EXPECT_EQ(line.text(), "xayß");
    line.handle(named(Key::Name::end));
    line.handle(named(Key::Name::erase));
    line.handle(typed("z"));
    EXPECT_EQ(line.text(), "xayßz");
}

TEST(LineEditor, DeletesWordsAndLines) {
    LineEditor line("rename one two  ");
    line.handle(control('w'));
    EXPECT_EQ(line.text(), "rename one ");
    line.handle(control('a'));
    line.handle(named(Key::Name::right));
    line.handle(control('u'));
    EXPECT_EQ(line.text(), "ename one ");
    line.handle(control('e'));
    line.handle(control('u'));
    EXPECT_EQ(line.text(), "");
}

TEST(LineEditor, LeavesOtherKeysToTheCaller) {
    LineEditor line("a");
    EXPECT_FALSE(line.handle(named(Key::Name::enter)));
    EXPECT_FALSE(line.handle(named(Key::Name::escape)));
    EXPECT_FALSE(line.handle(control('x')));
    EXPECT_EQ(line.text(), "a");
}

TEST(LineEditor, PastedLineBreaksDoNotEndTheLine) {
    LineEditor line;
    line.handle(Key{Key::Name::paste, "one\ntwo\r\n", 0});
    EXPECT_EQ(line.text(), "one two");
}

TEST(LineEditor, TheCursorIsAlwaysVisible) {
    LineEditor line("abcdefghij");
    EXPECT_EQ(line.view(20, "…").shown, "abcdefghij");
    EXPECT_EQ(line.view(20, "…").cursor_column, 10);
    EXPECT_EQ(line.view(6, "…").shown, "…ghij");
    EXPECT_EQ(line.view(6, "…").cursor_column, 5);
    line.handle(named(Key::Name::home));
    EXPECT_EQ(line.view(6, "…").shown, "abcde…");
    EXPECT_EQ(line.view(6, "…").cursor_column, 0);
}

TEST(LineEditor, RandomEditingKeepsTheRules) {
    std::mt19937 random(5);
    const std::string letters[] = {"a", "ß", "日", "\xCC\x81", " ", "\xFF", "\x1b"};
    const Key::Name moves[] = {Key::Name::left, Key::Name::right, Key::Name::home,
                               Key::Name::end,  Key::Name::erase, Key::Name::backspace};
    LineEditor line;
    for (int round = 0; round < 50000; ++round) {
        if (random() % 2 == 0) {
            line.handle(typed(letters[random() % std::size(letters)]));
        } else {
            line.handle(named(moves[random() % std::size(moves)]));
        }
        ASSERT_LE(line.cursor(), line.text().size());
        const int columns = 1 + static_cast<int>(random() % 12);
        const auto view = line.view(columns, "…");
        ASSERT_LE(term::width_of(view.shown), columns);
        ASSERT_GE(view.cursor_column, 0);
        ASSERT_LT(view.cursor_column, columns);
        if (line.text().size() > 60) line.replace({});
    }
}

}  // namespace
