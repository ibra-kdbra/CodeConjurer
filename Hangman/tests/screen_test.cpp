#include "game_screen.h"

#include <gtest/gtest.h>

using namespace hangman;

namespace {

std::vector<Entry> listOf(const std::string& word, const std::string& hint = "Ships are safe here") {
    Entry entry;
    entry.word = word;
    if (!hint.empty()) {
        entry.hints = {hint};
    }
    return {entry};
}

// A screen with a list of one word, which makes every round the same.
struct Game {
    explicit Game(const std::string& word = "harbour", const Rules& rules = {}, GameScreen::Settings settings = {"list", {}, true})
        : session(listOf(word), Session::Settings{rules, 1, true, true}, statistics), screen(session, settings) {}

    void type(const std::u32string& letters) {
        for (char32_t c : letters) {
            screen.typed(c);
        }
    }
    void press(Key key) {
        screen.keyDown(key);
        screen.keyUp(key);
    }
    std::vector<std::uint8_t> picture() {
        Canvas canvas(1080, 820);
        screen.draw(canvas);
        return canvas.pixels();
    }
    void clickOn(const Box& box) { screen.click(box.centre()); }

    StatisticsFile statistics{""};
    Session session;
    GameScreen screen;
};

using Mode = GameScreen::Mode;

} // namespace

TEST(Screen, AWholeRoundWithTheKeyboard) {
    Game game;
    game.type(U"Hx");
    EXPECT_EQ(game.screen.describe().message, U"X is wrong.");
    EXPECT_EQ(game.screen.takeSounds(), (std::vector<Sound>{Sound::Right, Sound::Wrong}));
    game.type(U"X");
    EXPECT_EQ(game.screen.describe().message, U"X was already guessed.");
    EXPECT_EQ(game.session.round().errors(), 1);
    EXPECT_TRUE(game.screen.takeSounds().empty());
    game.type(U"arbou");
    EXPECT_EQ(game.screen.mode(), Mode::Result);
    EXPECT_EQ(game.screen.takeSounds().back(), Sound::Won);
    const ScreenText text = game.screen.describe();
    EXPECT_EQ(text.panel.at(0).text, U"You win!");
    EXPECT_EQ(text.panel.at(1).text, U"The word is “harbour”");
    EXPECT_EQ(text.panel.at(2).text, U"55 points, 1 error");
    EXPECT_EQ(text.panel.at(3).text, U"Enter: next word");
    EXPECT_EQ(text.hint, U"Ships are safe here");
    EXPECT_EQ(text.counters, U"Won 1   Lost 0   Series 1   Best 1   Points 55");
    game.press(Key::Enter);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    EXPECT_FALSE(game.screen.isFinished());
}

TEST(Screen, EveryRoundLooksLikeTheFirstOne) {
    Game game("harbour", {}, {"list", {}, true});
    const auto cells = [&game] {
        const ScreenText text = game.screen.describe();
        EXPECT_TRUE(text.message.empty());
        EXPECT_TRUE(text.panel.empty());
        EXPECT_EQ(text.count, U"7 letters, 0 of 6 errors");
        // The counters differ from round to round, everything below them has to be equal.
        auto pixels = game.picture();
        pixels.erase(pixels.begin(), pixels.begin() + 1080 * 4 * 60);
        return pixels;
    };
    const auto first = cells();
    game.type(U"abcdefg");
    game.press(Key::F3);
    game.press(Key::Enter);
    EXPECT_EQ(cells(), first) << "after a loss";
    game.type(U"zharbou");
    game.press(Key::Space);
    EXPECT_EQ(cells(), first) << "after a win";
}

TEST(Screen, BlanksAreVisibleBeforeTheFirstLetter) {
    Game game("ab");
    Canvas canvas(640, 480);
    game.screen.draw(canvas);
    const Layout layout = arrange(game.screen.describe(), 640, 480);
    for (const Box& cell : layout.cells) {
        const Color blank = canvas.at(static_cast<int>(cell.centre().x),
                                      static_cast<int>(cell.y + kCellBase * layout.wordSize));
        EXPECT_LT(blank.red, 100);
    }
}

TEST(Screen, EachErrorChangesThePicture) {
    Game game;
    const Box place = arrange(game.screen.describe(), 1080, 820).picture;
    const auto gallows = [&] {
        Canvas canvas(1080, 820);
        game.screen.draw(canvas);
        std::vector<int> pixels;
        for (int y = static_cast<int>(place.y); y < static_cast<int>(place.bottom()); ++y) {
            for (int x = static_cast<int>(place.x); x < static_cast<int>(place.right()); ++x) {
                pixels.push_back(canvas.at(x, y).red);
            }
        }
        return pixels;
    };
    std::vector<std::vector<int>> seen{gallows()};
    for (char32_t c : std::u32string(U"qwtyip")) {
        game.type(std::u32string(1, c));
        const auto now = gallows();
        EXPECT_EQ(std::count(seen.begin(), seen.end(), now), 0);
        seen.push_back(now);
    }
    EXPECT_EQ(game.session.round().outcome(), Outcome::Lost);
}

TEST(Screen, TheKeyThatEndsARoundDoesNotStartTheNext) {
    Game game("ab");
    game.press(Key::Tab);
    game.type(U"ab");
    game.screen.keyDown(Key::Enter);
    EXPECT_EQ(game.screen.mode(), Mode::Result);
    for (int i = 0; i < 5; ++i) {
        game.screen.keyDown(Key::Enter); // the system repeats a held key
        game.screen.typed(U'\r');
    }
    EXPECT_EQ(game.screen.mode(), Mode::Result);
    game.screen.keyUp(Key::Enter);
    game.screen.keyDown(Key::Enter);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
}

TEST(Screen, KeysAreReleasedWhenTheFocusIsLost) {
    Game game("ab");
    game.screen.keyDown(Key::Escape);
    EXPECT_EQ(game.screen.mode(), Mode::Leaving);
    game.screen.focusLost(); // the key goes up while another window has the focus
    game.screen.keyDown(Key::Escape);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);

    // The change to the full screen takes the focus away as well, while F11 is still held.
    game.screen.keyDown(Key::F11);
    EXPECT_TRUE(game.screen.takeFullScreenRequest());
    game.screen.focusLost();
    game.screen.keyDown(Key::F11);
    EXPECT_FALSE(game.screen.takeFullScreenRequest());
}

TEST(Screen, TheBlankThatStartsARoundIsNoGuess) {
    Game game("ab");
    game.type(U"ab");
    game.press(Key::Space);
    game.screen.typed(U' ');
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    EXPECT_TRUE(game.session.round().guessed().empty());
    EXPECT_TRUE(game.screen.describe().message.empty());
}

TEST(Screen, WholeWordEntry) {
    Game game("T-shirt");
    game.press(Key::Tab);
    game.screen.typed(U'\t');
    EXPECT_EQ(game.screen.mode(), Mode::WordEntry);
    game.type(U"skirtx");
    game.screen.typed(U'\b');
    game.press(Key::Backspace);
    EXPECT_EQ(game.screen.describe().panel.at(1).text, U"skirt|");
    EXPECT_TRUE(game.session.round().guessed().empty()) << "letters go into the line, not into the game";
    game.press(Key::Enter);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    EXPECT_EQ(game.session.round().errors(), 1);
    EXPECT_EQ(game.screen.describe().message, U"“skirt” is wrong.");

    game.press(Key::Tab);
    EXPECT_EQ(game.screen.describe().panel.at(1).text, U"|");
    game.type(U"shirt");
    game.press(Key::Escape);
    EXPECT_EQ(game.session.round().errors(), 1) << "Escape does not guess";
    game.press(Key::Tab);
    game.press(Key::Enter);
    EXPECT_EQ(game.session.round().errors(), 1) << "an empty line costs nothing";
    game.press(Key::Tab);
    game.type(U"t shirt");
    game.press(Key::Enter);
    EXPECT_EQ(game.session.round().outcome(), Outcome::Won);

    Game endless;
    endless.press(Key::Tab);
    endless.type(std::u32string(5000, U'x'));
    EXPECT_LE(endless.screen.describe().panel.at(1).text.size(), 61u);
    endless.press(Key::Backspace);
}

TEST(Screen, EscapeAsksOnlyInARunningRound) {
    Game game("ab");
    game.press(Key::Escape);
    EXPECT_EQ(game.screen.mode(), Mode::Leaving);
    EXPECT_FALSE(game.screen.isFinished());
    game.press(Key::Escape);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    game.press(Key::Escape);
    game.type(U"n");
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    EXPECT_TRUE(game.session.round().guessed().empty()) << "the answer is no guess";
    game.press(Key::Escape);
    game.type(U"b");
    EXPECT_TRUE(game.session.round().guessed().empty());
    game.press(Key::Enter);
    EXPECT_TRUE(game.screen.isFinished());

    Game yes("ab");
    yes.press(Key::Escape);
    yes.type(U"Y");
    EXPECT_TRUE(yes.screen.isFinished());

    Game over("ab");
    over.type(U"ab");
    over.press(Key::Escape);
    EXPECT_TRUE(over.screen.isFinished());
}

TEST(Screen, FullScreenAndSoundChangeOncePerKeyPress) {
    Game game;
    game.screen.keyDown(Key::F11);
    EXPECT_TRUE(game.screen.takeFullScreenRequest());
    for (int i = 0; i < 10; ++i) {
        game.screen.keyDown(Key::F11);
        EXPECT_FALSE(game.screen.takeFullScreenRequest());
    }
    game.screen.keyUp(Key::F11);
    game.screen.keyDown(Key::F11);
    EXPECT_TRUE(game.screen.takeFullScreenRequest());

    EXPECT_TRUE(game.screen.soundOn());
    game.screen.keyDown(Key::F4);
    game.screen.keyDown(Key::F4);
    EXPECT_FALSE(game.screen.soundOn());
    game.type(U"hz");
    EXPECT_TRUE(game.screen.takeSounds().empty());
    game.screen.keyUp(Key::F4);
    game.press(Key::F4);
    game.type(U"a");
    EXPECT_EQ(game.screen.takeSounds().size(), 1u) << "nothing old is played later";
}

TEST(Screen, HelpDoesNotTouchTheRound) {
    Game game("ab");
    game.type(U"a");
    const auto before = game.picture();
    game.press(Key::F1);
    EXPECT_EQ(game.screen.mode(), Mode::Help);
    EXPECT_NE(game.picture(), before);
    game.type(U"b");
    game.press(Key::Tab);
    game.press(Key::F3);
    game.press(Key::F1);
    EXPECT_EQ(game.picture(), before);
    game.press(Key::F1);
    game.press(Key::Escape);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);
    EXPECT_EQ(game.session.round().outcome(), Outcome::Running);
}

TEST(Screen, HelpPageFitsIntoEveryWindow) {
    for (const auto& [width, height] : {std::pair{640, 480}, {1080, 820}, {1920, 1080}}) {
        const HelpLayout page = arrangeHelp(U"Hangman: guess the word before the figure is complete", helpRows(), width, height);
        const Box window{0, 0, static_cast<float>(width), static_cast<float>(height)};
        std::vector<TextBlock> blocks{page.title};
        for (const auto& [key, meaning] : page.rows) {
            blocks.push_back(key);
            blocks.push_back(meaning);
            EXPECT_GE(key.size, 7);
        }
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            EXPECT_GE(blocks[i].box.x, 0);
            EXPECT_LE(blocks[i].box.right(), window.width);
            EXPECT_LE(blocks[i].box.bottom(), window.height);
            for (std::size_t k = 0; k < i; ++k) {
                EXPECT_FALSE(blocks[i].box.shrunk(0.01f).overlaps(blocks[k].box.shrunk(0.01f)));
            }
        }
    }
}

TEST(Screen, GivingUpShowsTheWord) {
    Game game;
    game.press(Key::F3);
    EXPECT_EQ(game.screen.mode(), Mode::Result);
    EXPECT_EQ(game.screen.describe().panel.at(0).text, U"You gave up.");
    EXPECT_EQ(game.screen.describe().panel.at(1).text, U"The word is “harbour”");
    EXPECT_EQ(game.screen.takeSounds(), (std::vector<Sound>{Sound::Lost}));
}

TEST(Screen, HiddenHint) {
    Game game("harbour", {6, false, true});
    EXPECT_EQ(game.screen.describe().hint, U"The hint is hidden. F2 shows it and costs one error.");
    EXPECT_EQ(game.screen.describe().buttons.size(), 5u);
    game.press(Key::F2);
    EXPECT_EQ(game.screen.describe().hint, U"Ships are safe here");
    EXPECT_EQ(game.session.round().errors(), 1);
    EXPECT_EQ(game.screen.describe().buttons.size(), 4u);
    game.press(Key::F2);
    EXPECT_EQ(game.session.round().errors(), 1);

    Game last("harbour", {1, false, true});
    last.press(Key::F2);
    EXPECT_EQ(last.screen.mode(), Mode::Result);
}

TEST(Screen, WordWithoutHint) {
    StatisticsFile statistics("");
    Session session(listOf("spoon", ""), {}, statistics);
    const GameScreen screen(session, {"list", {}, true});
    EXPECT_EQ(screen.describe().hint, U"no hint");
}

TEST(Screen, KeysAndButtonsWorkWithTheMouse) {
    Game game("ab");
    game.picture();
    Layout layout = arrange(game.screen.describe(), 1080, 820);
    game.clickOn(layout.keys.at(25));
    EXPECT_EQ(game.session.round().errors(), 1);
    EXPECT_EQ(game.screen.describe().message, U"Z is wrong.");
    game.clickOn(layout.picture);
    game.clickOn(layout.word);
    EXPECT_EQ(game.session.round().errors(), 1);
    game.clickOn(layout.keys.at(0));
    game.clickOn(layout.keys.at(1));
    EXPECT_EQ(game.screen.mode(), Mode::Result);

    game.picture();
    game.clickOn(layout.picture);
    EXPECT_EQ(game.screen.mode(), Mode::Result) << "a double click must not skip the result";
    game.screen.passTime(1);
    game.clickOn(layout.picture);
    EXPECT_EQ(game.screen.mode(), Mode::Playing);

    game.picture();
    game.clickOn(layout.buttons.at(0).box);
    EXPECT_EQ(game.screen.mode(), Mode::WordEntry);
    game.type(U"ab");
    game.picture();
    layout = arrange(game.screen.describe(), 1080, 820);
    game.clickOn(layout.buttons.at(0).box);
    EXPECT_EQ(game.screen.mode(), Mode::Result);
    EXPECT_EQ(game.session.total().won, 2u);
}

TEST(Screen, EveryGuessedLetterIsVisible) {
    Game game("ab");
    EXPECT_EQ(game.screen.describe().keys.size(), 26u);
    game.type(U"ßжzß"); // the list needs none of them, but they cost errors like every other letter
    EXPECT_EQ(game.session.round().errors(), 3);
    const std::vector<char32_t> keys = game.screen.describe().keys;
    ASSERT_EQ(keys.size(), 28u);
    EXPECT_EQ(keys[25], U'z');
    EXPECT_EQ(keys[26], U'ß');
    EXPECT_EQ(keys[27], U'ж');

    const auto before = game.picture();
    const Layout layout = arrange(game.screen.describe(), 1080, 820);
    game.clickOn(layout.keys.at(26));
    EXPECT_EQ(game.screen.describe().message, U"ẞ was already guessed.");
    game.press(Key::F3);
    game.press(Key::Enter);
    EXPECT_EQ(game.screen.describe().keys.size(), 26u) << "the next round begins without them";
    EXPECT_NE(game.picture(), before);
}

TEST(Screen, NextRoundWithoutAKeyOnlyOnRequest) {
    Game waits("ab");
    waits.type(U"ab");
    waits.screen.passTime(10000);
    EXPECT_EQ(waits.screen.mode(), Mode::Result);

    Game goesOn("ab", {}, {"list", 3.0, true});
    goesOn.type(U"ab");
    goesOn.screen.passTime(2.9);
    EXPECT_EQ(goesOn.screen.mode(), Mode::Result);
    goesOn.press(Key::F1);
    goesOn.screen.passTime(60);
    goesOn.press(Key::F1);
    EXPECT_EQ(goesOn.screen.mode(), Mode::Result) << "reading the help stops the clock";
    goesOn.screen.passTime(0.2);
    EXPECT_EQ(goesOn.screen.mode(), Mode::Playing);
}

TEST(Screen, DrawsOnlyWhenSomethingChanged) {
    Game game;
    EXPECT_TRUE(game.screen.needsDrawing());
    game.picture();
    EXPECT_FALSE(game.screen.needsDrawing());
    game.screen.passTime(5);
    game.type(U"5 -");
    game.press(Key::Backspace);
    EXPECT_FALSE(game.screen.needsDrawing());
    game.type(U"h");
    EXPECT_TRUE(game.screen.needsDrawing());
}

TEST(Screen, NameOfTheListIsShown) {
    const auto source = [](const std::string& name) {
        StatisticsFile statistics("");
        Session session(listOf("ab"), {}, statistics);
        return GameScreen(session, {name, {}, true}).describe().source;
    };
    EXPECT_EQ(source("built-in list"), U"Words: built-in list");
    const std::u32string shortened = source("/home/somebody/" + std::string(200, 'x') + "/words.csv");
    EXPECT_EQ(shortened.substr(0, 9), U"Words: …x");
    EXPECT_EQ(shortened.substr(shortened.size() - 10), U"/words.csv");
    EXPECT_LE(shortened.size(), 60u);
}

TEST(Screen, EverythingInEveryModeIsReadableInEveryAlphabet) {
    for (const char* word : {"Ёлка", "Οδυσσέας", "漢字 a", "Łódź"}) {
        Game game(word, {26, true, true}, {"list", {}, true});
        for (const auto& [width, height] : {std::pair{640, 480}, {1920, 1080}}) {
            Canvas canvas(width, height);
            game.screen.draw(canvas);
            game.press(Key::Tab);
            game.screen.draw(canvas);
            game.press(Key::Escape);
            game.press(Key::Escape);
            game.screen.draw(canvas);
            game.press(Key::Escape);
            game.press(Key::F3);
            game.screen.draw(canvas);
            game.press(Key::Enter);
        }
        EXPECT_EQ(game.session.total().lost, 2u);
    }
}
