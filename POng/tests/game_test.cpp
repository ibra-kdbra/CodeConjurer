#include "game.h"

#include <gtest/gtest.h>

#include <vector>

using namespace pong;
using Screen = Game::Screen;

namespace {

const std::vector<Key> kAllKeys{Key::Go,     Key::Pause,    Key::Sound,   Key::FullScreen, Key::Quit,
                                Key::LeftUp, Key::LeftDown, Key::RightUp, Key::RightDown};
const std::vector<Screen> kAllScreens{Screen::Title, Screen::Waiting, Screen::Rally, Screen::Paused, Screen::Over};

GameSettings settingsFor(Control control, bool twoPlayers = false) {
    GameSettings settings;
    settings.control = control;
    settings.twoPlayers = twoPlayers;
    settings.points = 1;
    settings.seed = 5;
    return settings;
}

void tap(Game& game, Key key) {
    game.press(key);
    game.release(key);
}

void run(Game& game, double seconds) {
    for (int i = 0; i < seconds * kStepsPerSecond; ++i) {
        game.step();
    }
}

// Both paddles keep out of the way until the rally is over.
void loseTheBall(Game& game) {
    while (game.screen() == Screen::Rally) {
        const double y = heightAt(game.match().ball(), game.match().ball().vx < 0 ? kLeftLine : kRightLine);
        game.place(Side::Left, y > kMiddle ? 0 : 480);
        game.place(Side::Right, y > kMiddle ? 0 : 480);
        game.step();
    }
}

Game gameAt(Screen screen, const GameSettings& settings) {
    Game game(settings);
    if (screen == Screen::Title) {
        return game;
    }
    tap(game, Key::Go);
    if (screen == Screen::Waiting) {
        return game;
    }
    tap(game, Key::Go);
    if (screen == Screen::Over) {
        loseTheBall(game);
    }
    if (screen == Screen::Paused) {
        run(game, 0.1);
        tap(game, Key::Pause);
    }
    return game;
}

double right(const Game& game) {
    return game.match().paddle(Side::Right);
}

double left(const Game& game) {
    return game.match().paddle(Side::Left);
}

} // namespace

TEST(Game, EveryKeyInEveryState) {
    for (const Screen screen : kAllScreens) {
        for (const Key key : kAllKeys) {
            Game game = gameAt(screen, settingsFor(Control::Mouse));
            ASSERT_EQ(game.screen(), screen);
            Screen expected = screen;
            if (key == Key::Go) {
                expected = screen == Screen::Title     ? Screen::Waiting
                           : screen == Screen::Waiting ? Screen::Rally
                           : screen == Screen::Over    ? Screen::Waiting
                                                       : Screen::Rally;
            }
            if (key == Key::Pause && (screen == Screen::Waiting || screen == Screen::Rally)) {
                expected = Screen::Paused;
            }
            if (key == Key::Pause && screen == Screen::Paused) {
                expected = Screen::Rally;
            }
            tap(game, key);
            EXPECT_EQ(game.screen(), expected) << static_cast<int>(screen) << " " << static_cast<int>(key);
            EXPECT_EQ(game.wantsToQuit(), key == Key::Quit);
            EXPECT_EQ(game.hasSound(), key != Key::Sound);
            EXPECT_EQ(game.isFullScreen(), key == Key::FullScreen);
        }
    }
}

TEST(Game, AHeldKeyActsOnce) {
    for (const Key key : {Key::Sound, Key::FullScreen, Key::Pause}) {
        Game game = gameAt(Screen::Rally, settingsFor(Control::Mouse));
        for (int i = 0; i < 50; ++i) {
            game.press(key);
        }
        EXPECT_EQ(game.hasSound(), key != Key::Sound);
        EXPECT_EQ(game.isFullScreen(), key == Key::FullScreen);
        EXPECT_EQ(game.screen() == Screen::Paused, key == Key::Pause);
        game.release(key);
        game.press(key);
        EXPECT_TRUE(game.hasSound());
        EXPECT_FALSE(game.isFullScreen());
        EXPECT_EQ(game.screen(), Screen::Rally);
    }
}

TEST(Game, SpaceHeldFromTheLastRallyDoesNotStartANewGame) {
    Game game = gameAt(Screen::Waiting, settingsFor(Control::Mouse));
    game.press(Key::Go); // the serve, and the finger stays on the key
    ASSERT_EQ(game.screen(), Screen::Rally);
    loseTheBall(game);
    ASSERT_EQ(game.screen(), Screen::Over);
    for (int i = 0; i < 50; ++i) {
        game.press(Key::Go);
    }
    EXPECT_EQ(game.screen(), Screen::Over);
    game.release(Key::Go);
    game.press(Key::Go);
    EXPECT_EQ(game.screen(), Screen::Waiting);
    EXPECT_EQ(game.match().score(Side::Left) + game.match().score(Side::Right), 0);
}

TEST(Game, APauseHasNoEffectOnTheBall) {
    GameSettings settings = settingsFor(Control::Mouse);
    settings.points = 5;
    Game game = gameAt(Screen::Rally, settings);
    Game paused = game;
    for (int i = 0; i < 300; ++i) {
        if (i % 7 == 0) {
            i % 2 == 0 ? tap(paused, Key::Pause) : paused.focusLost();
            ASSERT_EQ(paused.screen(), Screen::Paused);
            const Match::Events events = paused.step();
            ASSERT_FALSE(events.paddle || events.wall || events.point);
            run(paused, 0.2);
            tap(paused, i % 3 == 0 ? Key::Pause : Key::Go);
        }
        game.step();
        paused.step();
        ASSERT_EQ(paused.match().ball().x, game.match().ball().x);
        ASSERT_EQ(paused.match().ball().y, game.match().ball().y);
        ASSERT_EQ(left(paused), left(game));
        if (game.screen() == Screen::Waiting) {
            tap(game, Key::Go);
            tap(paused, Key::Go);
        }
    }
    EXPECT_EQ(paused.steps(), game.steps());
}

TEST(Game, FocusLost) {
    for (const Screen screen : kAllScreens) {
        Game game = gameAt(screen, settingsFor(Control::Mouse));
        game.focusLost();
        const bool stays = screen == Screen::Title || screen == Screen::Over;
        EXPECT_EQ(game.screen(), stays ? screen : Screen::Paused);
    }
    Game waiting = gameAt(Screen::Waiting, settingsFor(Control::Mouse));
    waiting.focusLost();
    tap(waiting, Key::Go);
    EXPECT_EQ(waiting.screen(), Screen::Waiting) << "going on does not serve";
}

TEST(Game, PaddlesWaitForTheFirstInput) {
    for (const Control control : {Control::Mouse, Control::Keyboard, Control::Joystick}) {
        Game game = gameAt(Screen::Waiting, settingsFor(control));
        run(game, 1);
        EXPECT_DOUBLE_EQ(right(game), 240);
        EXPECT_DOUBLE_EQ(left(game), 240);
    }
}

TEST(Game, TheMouse) {
    Game game = gameAt(Screen::Waiting, settingsFor(Control::Mouse));
    for (const auto& [pointer, paddle] : std::vector<std::pair<double, double>>{{100, 100}, {0, 30}, {480, 450}, {31, 31}}) {
        game.pointAt(pointer);
        game.step();
        EXPECT_DOUBLE_EQ(right(game), paddle);
    }
    game.press(Key::RightDown);
    game.moveStick(1, 1);
    run(game, 0.5);
    EXPECT_DOUBLE_EQ(right(game), 31) << "other controls have no effect";

    // A new game begins in the middle again.
    tap(game, Key::Go);
    loseTheBall(game);
    game.pointAt(100);
    tap(game, Key::Go);
    run(game, 0.5);
    EXPECT_DOUBLE_EQ(right(game), 240);
    game.pointAt(100);
    game.step();
    EXPECT_DOUBLE_EQ(right(game), 100);
}

TEST(Game, TheKeys) {
    Game game = gameAt(Screen::Waiting, settingsFor(Control::Keyboard));
    game.press(Key::RightUp);
    run(game, 0.25);
    EXPECT_NEAR(right(game), 240 - 125, 1e-6) << "500 units per second";
    game.press(Key::RightDown);
    run(game, 0.25);
    EXPECT_NEAR(right(game), 240 - 125, 1e-6) << "opposite keys cancel each other";
    game.release(Key::RightUp);
    run(game, 0.25);
    EXPECT_NEAR(right(game), 240, 1e-6);
    run(game, 1);
    EXPECT_DOUBLE_EQ(right(game), 450);
    game.release(Key::RightDown);
    run(game, 0.1);
    EXPECT_DOUBLE_EQ(right(game), 450);
    game.press(Key::LeftUp);
    game.pointAt(100);
    run(game, 0.5);
    EXPECT_DOUBLE_EQ(left(game), 240) << "W and S are for the second player only";
    EXPECT_DOUBLE_EQ(right(game), 450);
}

TEST(Game, TwoPlayers) {
    Game game = gameAt(Screen::Waiting, settingsFor(Control::Keyboard, true));
    game.press(Key::LeftDown);
    game.press(Key::RightUp);
    run(game, 0.25);
    EXPECT_NEAR(left(game), 240 + 125, 1e-6);
    EXPECT_NEAR(right(game), 240 - 125, 1e-6);
    game.press(Key::LeftUp);
    run(game, 0.25);
    EXPECT_NEAR(left(game), 240 + 125, 1e-6);
    game.release(Key::LeftUp);
    game.release(Key::LeftDown);
    tap(game, Key::Go);
    run(game, 0.3);
    EXPECT_NEAR(left(game), 240 + 125, 1e-6) << "no computer player";
}

TEST(Game, TheStick) {
    EXPECT_DOUBLE_EQ(stickSpeed(0), 0);
    EXPECT_DOUBLE_EQ(stickSpeed(0.15), 0);
    EXPECT_DOUBLE_EQ(stickSpeed(-0.15), 0);
    EXPECT_NEAR(stickSpeed(0.151), 0, 0.01) << "no jump at the edge of the dead zone";
    EXPECT_GT(stickSpeed(0.151), 0);
    EXPECT_NEAR(stickSpeed(0.575), 0.5, 1e-9);
    EXPECT_DOUBLE_EQ(stickSpeed(1), 1);
    EXPECT_DOUBLE_EQ(stickSpeed(-1), -1);
    EXPECT_DOUBLE_EQ(stickSpeed(-1.00003), -1) << "-32768 is a little more than -32767";

    Game game = gameAt(Screen::Waiting, settingsFor(Control::Joystick));
    game.moveStick(-0.575, 0);
    run(game, 0.5);
    EXPECT_NEAR(right(game), 240 - 125, 1e-6);
    game.moveStick(0.1, 0);
    run(game, 0.5);
    EXPECT_NEAR(right(game), 240 - 125, 1e-6);
    game.moveStick(0, 1);
    run(game, 0.25);
    EXPECT_NEAR(right(game), 240, 1e-6) << "the cross has full speed";
    game.moveStick(0, 0);
    game.pointAt(50);
    game.press(Key::RightUp);
    run(game, 0.25);
    EXPECT_NEAR(right(game), 240, 1e-6);
    game.pressButton();
    EXPECT_EQ(game.screen(), Screen::Rally);
}

TEST(Game, TheControllerIsUnplugged) {
    for (const Screen screen : {Screen::Waiting, Screen::Rally, Screen::Paused}) {
        // Going on without it means going on with the mouse.
        Game game = gameAt(screen, settingsFor(Control::Joystick));
        game.moveStick(1, 0);
        game.controllerLost();
        EXPECT_EQ(game.screen(), Screen::Paused);
        EXPECT_TRUE(game.isControllerLost());
        tap(game, Key::Go);
        EXPECT_NE(game.screen(), Screen::Paused);
        EXPECT_FALSE(game.isControllerLost());
        EXPECT_EQ(game.control(), Control::Mouse);
        const double before = right(game);
        game.step();
        EXPECT_DOUBLE_EQ(right(game), before);
        game.pointAt(77);
        game.step();
        EXPECT_DOUBLE_EQ(right(game), 77);
        // It can still come back later.
        game.controllerBack();
        EXPECT_EQ(game.control(), Control::Joystick);
        game.step();
        EXPECT_DOUBLE_EQ(right(game), 77);

        // Or it is plugged in again during the pause.
        Game patient = gameAt(screen, settingsFor(Control::Joystick));
        patient.controllerLost();
        patient.controllerBack();
        EXPECT_EQ(patient.screen(), Screen::Paused);
        EXPECT_FALSE(patient.isControllerLost());
        patient.pressButton();
        EXPECT_EQ(patient.control(), Control::Joystick);
        EXPECT_NE(patient.screen(), Screen::Paused);
    }
    for (const Screen screen : {Screen::Title, Screen::Over}) {
        Game game = gameAt(screen, settingsFor(Control::Joystick));
        game.controllerLost();
        EXPECT_EQ(game.screen(), screen);
        EXPECT_TRUE(game.isControllerLost());
        tap(game, Key::Go);
        EXPECT_EQ(game.screen(), Screen::Waiting);
        EXPECT_EQ(game.control(), Control::Mouse);
    }
    Game mouse = gameAt(Screen::Rally, settingsFor(Control::Mouse));
    mouse.controllerLost();
    EXPECT_EQ(mouse.screen(), Screen::Rally) << "nobody was using it";
}
