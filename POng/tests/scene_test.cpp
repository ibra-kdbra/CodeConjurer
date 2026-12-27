#include "pixel_letters.h"
#include "scene.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

using namespace pong;
using Screen = Game::Screen;

namespace {

bool overlap(double x1, double y1, double w1, double h1, double x2, double y2, double w2, double h2) {
    return x1 < x2 + w2 && x2 < x1 + w1 && y1 < y2 + h2 && y2 < y1 + h1;
}

// Calls `check` with games in every state, for every way to play and with small and large scores.
void forEveryPicture(const std::function<void(const Game&, const std::string&)>& check) {
    for (const Control control : {Control::Mouse, Control::Keyboard, Control::Joystick}) {
        for (const bool twoPlayers : {false, true}) {
            for (const Level level : {Level::Easy, Level::Normal, Level::Hard}) {
                for (const int points : {1, 99}) {
                    for (const Side winner : {Side::Left, Side::Right}) {
                        GameSettings settings;
                        settings.control = control;
                        settings.twoPlayers = twoPlayers;
                        settings.level = level;
                        settings.points = points;
                        settings.seed = 3;
                        Game game(settings);
                        const auto look = [&](const std::string& name) {
                            check(game, name);
                            Game quiet = game;
                            quiet.press(Key::Sound);
                            check(quiet, name + ", quiet");
                            Game lost = game;
                            lost.controllerLost();
                            check(lost, name + ", controller unplugged");
                        };
                        look("title");
                        game.pressButton();
                        look("waiting");
                        int leftPoints = 0;
                        int rightPoints = 0;
                        while (game.screen() != Screen::Over) {
                            // Up to 98 : 98, then the last point.
                            const Side side = leftPoints == points - 1 && rightPoints == points - 1 ? winner
                                              : leftPoints < points - 1                             ? Side::Left
                                                                                                    : Side::Right;
                            (side == Side::Left ? leftPoints : rightPoints) += 1;
                            game.pressButton();
                            while (game.screen() == Screen::Rally) {
                                const Ball& ball = game.match().ball();
                                const double y = heightAt(ball, side == Side::Left ? kRightLine : kLeftLine);
                                game.place(side, ball.y);
                                game.place(opposite(side), y > kMiddle ? 0 : 480);
                                game.step();
                            }
                        }
                        look("over");
                        Game paused(settings);
                        paused.pressButton();
                        paused.pressButton();
                        check(paused, "rally");
                        paused.press(Key::Pause);
                        check(paused, "paused");
                        paused.controllerLost();
                        check(paused, "paused, controller unplugged");
                    }
                }
            }
        }
    }
}

bool says(const Scene& scene, const std::string& text) {
    return std::any_of(scene.labels.begin(), scene.labels.end(),
                       [&](const Label& label) { return label.text.find(text) != std::string::npos; });
}

GameSettings simple(bool twoPlayers = false) {
    GameSettings settings;
    settings.twoPlayers = twoPlayers;
    settings.points = 1;
    return settings;
}

Game finished(const GameSettings& settings, Side winner) {
    Game game(settings);
    game.pressButton();
    while (game.screen() != Screen::Over) {
        game.pressButton();
        const Ball& ball = game.match().ball();
        game.place(winner, ball.y);
        game.place(opposite(winner), heightAt(ball, winner == Side::Left ? kRightLine : kLeftLine) > kMiddle ? 0 : 480);
        game.step();
    }
    return game;
}

} // namespace

TEST(Letters, EveryLetterIsFiveBySevenAndUnique) {
    std::set<std::string> pictures;
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,:!?-'/()")) {
        const LetterRows* rows = letterRows(c);
        ASSERT_NE(rows, nullptr) << c;
        std::string picture;
        for (const char* row : *rows) {
            EXPECT_EQ(std::string(row).size(), 5U) << c;
            EXPECT_EQ(std::string(row).find_first_not_of("#."), std::string::npos) << c;
            picture += row;
        }
        EXPECT_TRUE(pictures.insert(picture).second) << c << " looks like another letter";
    }
    EXPECT_EQ(letterRows('a'), nullptr);
    EXPECT_EQ(letterRows('\n'), nullptr);
    EXPECT_EQ(widthInSquares(""), 0);
    EXPECT_EQ(widthInSquares("A"), 5);
    EXPECT_EQ(widthInSquares("AB"), 11);
}

TEST(Scene, AllTextsAreInsideTheFieldAndCanBeRead) {
    int pictures = 0;
    std::set<std::string> texts;
    forEveryPicture([&](const Game& game, const std::string& name) {
        ++pictures;
        const Scene scene = compose(game);
        for (const Label& label : scene.labels) {
            texts.insert(label.text);
            ASSERT_GE(label.x, 0) << name << ": " << label.text;
            ASSERT_GE(label.y, 0) << name << ": " << label.text;
            ASSERT_LE(label.x + label.width(), 640) << name << ": " << label.text;
            ASSERT_LE(label.y + label.height(), 480) << name << ": " << label.text;
            ASSERT_GE(label.size, 2) << name << ": " << label.text;
            for (const char c : label.text) {
                ASSERT_NE(letterRows(c), nullptr) << label.text;
            }
            // Not on a paddle, wherever that is.
            for (const double paddle : {40.0, 590.0}) {
                ASSERT_FALSE(overlap(label.x, label.y, label.width(), label.height(), paddle, 0, 10, 480)) << label.text;
            }
            for (const Label& other : scene.labels) {
                ASSERT_TRUE(&label == &other || !overlap(label.x, label.y, label.width(), label.height(), other.x,
                                                         other.y, other.width(), other.height()))
                    << name << ": " << label.text << " / " << other.text;
            }
        }
        for (const Shape& shape : scene.shapes) {
            ASSERT_GT(shape.width, 0);
            ASSERT_GT(shape.height, 0);
            ASSERT_TRUE(shape.x >= -10 && shape.x + shape.width <= 650) << name;
            ASSERT_TRUE(shape.y >= -1e-9 && shape.y + shape.height <= 480 + 1e-9) << name;
        }
    });
    EXPECT_GT(pictures, 500);
    for (const char* text : {"99", "98", "0", "COMPUTER WINS", "YOU WIN", "LEFT WINS", "RIGHT WINS", "PAUSE", "PONG"}) {
        EXPECT_EQ(texts.count(text), 1U) << text << " was measured";
    }
}

TEST(Scene, EveryPictureSaysWhatToPress) {
    forEveryPicture([](const Game& game, const std::string& name) {
        const Scene scene = compose(game);
        ASSERT_TRUE(says(scene, "ESC QUIT")) << name;
        if (game.screen() != Screen::Rally) {
            const bool hasController = game.control() == Control::Joystick && !game.isControllerLost();
            ASSERT_TRUE(says(scene, hasController ? "PRESS A BUTTON" : "PRESS SPACE")) << name;
        }
        ASSERT_EQ(says(scene, "CONTROLLER UNPLUGGED"), game.isControllerLost()) << name;
    });
}

TEST(Scene, TheWinner) {
    EXPECT_TRUE(says(compose(finished(simple(), Side::Right)), "YOU WIN"));
    EXPECT_TRUE(says(compose(finished(simple(), Side::Left)), "COMPUTER WINS"));
    EXPECT_TRUE(says(compose(finished(simple(true), Side::Right)), "RIGHT WINS"));
    EXPECT_TRUE(says(compose(finished(simple(true), Side::Left)), "LEFT WINS"));
}

TEST(Scene, PaddlesAndBallAreWhereTheRulesSay) {
    Game game(simple());
    game.pressButton();
    game.place(Side::Left, 100);
    game.place(Side::Right, 400);
    game.step();
    const auto has = [](const Scene& scene, double x, double y, double width, double height) {
        return std::any_of(scene.shapes.begin(), scene.shapes.end(), [&](const Shape& shape) {
            return std::abs(shape.x - x) + std::abs(shape.y - y) + std::abs(shape.width - width) +
                           std::abs(shape.height - height) <
                       1e-9 &&
                   shape.shade == Shade::White;
        });
    };
    const Scene scene = compose(game);
    EXPECT_TRUE(has(scene, 40, 70, 10, 60)) << "front side 50 units from the edge";
    EXPECT_TRUE(has(scene, 590, 370, 10, 60));
    EXPECT_TRUE(has(scene, 315, 235, 10, 10));
}
