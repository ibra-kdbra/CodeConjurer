#include "scene.h"

#include "pixel_letters.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pong {
namespace {

constexpr double kCentre = kFieldWidth / 2;
constexpr double kTextWidth = 500; // between the paddles
constexpr double kLineWidth = 4;
constexpr double kDash = 16; // and the same length for the gap

class Painter {
public:
    void box(double x, double y, double width, double height, Shade shade) {
        scene_.shapes.push_back({x, y, width, height, shade});
    }

    void text(const Label& label) {
        for (std::size_t i = 0; i < label.text.size(); ++i) {
            const LetterRows* rows = letterRows(label.text[i]);
            if (rows == nullptr) {
                continue;
            }
            const double left = label.x + static_cast<double>(i) * kLetterPitch * label.size;
            for (int row = 0; row < kLetterHeight; ++row) {
                const std::string squares = (*rows)[static_cast<std::size_t>(row)];
                for (std::size_t begin = squares.find('#'); begin != std::string::npos;) {
                    const std::size_t end = std::min(squares.find('.', begin), squares.size());
                    box(left + static_cast<double>(begin) * label.size, label.y + row * label.size,
                        static_cast<double>(end - begin) * label.size, label.size, label.shade);
                    begin = squares.find('#', end);
                }
            }
        }
        scene_.labels.push_back(label);
    }

    // A line in the middle of the field, with letters as large as the space between the paddles allows.
    void centred(const std::string& text, double y, double largest, Shade shade, bool hasGround = false) {
        const double size = std::min(largest, std::floor(kTextWidth / widthInSquares(text)));
        Label label{text, 0, y, size, shade};
        label.x = kCentre - label.width() / 2;
        if (hasGround) {
            constexpr double kMargin = 6;
            box(label.x - kMargin, y - kMargin, label.width() + 2 * kMargin, label.height() + 2 * kMargin,
                Shade::Black);
        }
        this->text(label);
    }

    Scene take() { return std::move(scene_); }

private:
    Scene scene_;
};

void paintMiddleLine(Painter& painter, double from) {
    for (double y = from; y < kFieldHeight; y += 2 * kDash) {
        painter.box(kCentre - kLineWidth / 2, y, kLineWidth, std::min(kDash, kFieldHeight - y), Shade::Grey);
    }
}

void paintPaddles(Painter& painter, const Match& match) {
    const auto top = [&](Side side) { return match.paddle(side) - kPaddleHeight / 2; };
    painter.box(kPaddleFront - kPaddleWidth, top(Side::Left), kPaddleWidth, kPaddleHeight, Shade::White);
    painter.box(kFieldWidth - kPaddleFront, top(Side::Right), kPaddleWidth, kPaddleHeight, Shade::White);
}

void paintBall(Painter& painter, const Ball& ball) {
    painter.box(ball.x - kBallSize / 2, ball.y - kBallSize / 2, kBallSize, kBallSize, Shade::White);
}

void paintScores(Painter& painter, const Game& game, bool withNames) {
    constexpr double kSize = 8;
    constexpr double kDistance = 40; // from the middle
    constexpr double kNameSize = 2;
    for (const Side side : {Side::Left, Side::Right}) {
        const auto beside = [&](const std::string& text, double y, double size, Shade shade) {
            Label label{text, 0, y, size, shade};
            label.x = side == Side::Left ? kCentre - kDistance - label.width() : kCentre + kDistance;
            painter.text(label);
        };
        beside(std::to_string(game.match().score(side)), 24, kSize, Shade::White);
        if (withNames) {
            const bool two = game.settings().twoPlayers;
            beside(side == Side::Left ? (two ? "LEFT" : "COMPUTER") : (two ? "RIGHT" : "YOU"), 92, kNameSize,
                   Shade::Grey);
        }
    }
}

std::string goKey(const Game& game) {
    return game.control() == Control::Joystick && !game.isControllerLost() ? "A BUTTON" : "SPACE";
}

std::string controlText(const Game& game) {
    const char* name = game.control() == Control::Mouse      ? "MOUSE"
                       : game.control() == Control::Keyboard ? "ARROW KEYS"
                                                             : "CONTROLLER";
    return game.settings().twoPlayers ? std::string("LEFT: W AND S    RIGHT: ") + name
                                      : std::string("YOUR PADDLE IS RIGHT: ") + name;
}

std::string levelText(const Game& game) {
    const GameSettings& settings = game.settings();
    std::string points = settings.points == 1 ? "1 POINT WINS" : std::to_string(settings.points) + " POINTS WIN";
    if (settings.twoPlayers) {
        return points;
    }
    const char* level = settings.level == Level::Easy ? "EASY" : settings.level == Level::Normal ? "NORMAL" : "HARD";
    return std::string("COMPUTER: ") + level + "    " + points;
}

std::string soundText(const Game& game) {
    return game.hasSound() ? "M SOUND: ON" : "M SOUND: OFF";
}

void paintLostController(Painter& painter, double y) {
    painter.centred("CONTROLLER UNPLUGGED", y, 3, Shade::White, true);
    painter.centred("PLUG IT IN OR GO ON WITH THE MOUSE", y + 30, 2, Shade::White, true);
}

void paintTitle(Painter& painter, const Game& game) {
    painter.centred("PONG", 64, 14, Shade::White);
    painter.centred(controlText(game), 206, 2, Shade::Grey);
    painter.centred(levelText(game), 232, 2, Shade::Grey);
    painter.centred("PRESS " + goKey(game) + " TO START", 284, 3, Shade::White);
    if (game.isControllerLost()) {
        paintLostController(painter, 330);
    }
    painter.centred("P PAUSE    " + soundText(game), 408, 2, Shade::Grey);
    painter.centred("F11 FULL SCREEN    ESC QUIT", 434, 2, Shade::Grey);
}

std::string winnerText(const Game& game) {
    const bool isLeft = game.match().leader() == Side::Left;
    if (game.settings().twoPlayers) {
        return isLeft ? "LEFT WINS" : "RIGHT WINS";
    }
    return isLeft ? "COMPUTER WINS" : "YOU WIN";
}

} // namespace

double Label::width() const {
    return widthInSquares(text) * size;
}

double Label::height() const {
    return kLetterHeight * size;
}

Scene compose(const Game& game) {
    constexpr double kBottomLine = 458;
    Painter painter;
    const Match& match = game.match();
    const Game::Screen screen = game.screen();
    paintPaddles(painter, match);
    switch (screen) {
    case Game::Screen::Title:
        paintTitle(painter, game);
        break;
    case Game::Screen::Waiting:
        paintMiddleLine(painter, 8);
        paintScores(painter, game, true);
        painter.centred("PRESS " + goKey(game) + " TO SERVE", 300, 3, Shade::White, true);
        painter.centred("P PAUSE    ESC QUIT", kBottomLine, 2, Shade::Grey, true);
        paintBall(painter, match.ball());
        break;
    case Game::Screen::Rally:
        paintMiddleLine(painter, 8);
        paintScores(painter, game, false);
        painter.centred("P PAUSE    ESC QUIT", kBottomLine, 2, Shade::Grey, true);
        paintBall(painter, match.ball());
        break;
    case Game::Screen::Paused:
        paintMiddleLine(painter, 8);
        paintScores(painter, game, true);
        paintBall(painter, match.ball());
        painter.centred("PAUSE", 150, 8, Shade::White, true);
        painter.centred("PRESS " + goKey(game) + " TO GO ON", 300, 3, Shade::White, true);
        if (game.isControllerLost()) {
            paintLostController(painter, 340);
        }
        painter.centred(soundText(game) + "    ESC QUIT", kBottomLine, 2, Shade::Grey, true);
        break;
    case Game::Screen::Over:
        paintScores(painter, game, true);
        painter.centred(winnerText(game), 180, 6, Shade::White);
        painter.centred("PRESS " + goKey(game) + " FOR A NEW GAME", 300, 3, Shade::White);
        if (game.isControllerLost()) {
            paintLostController(painter, 340);
        }
        painter.centred(soundText(game) + "    ESC QUIT", kBottomLine, 2, Shade::Grey);
        break;
    }
    return painter.take();
}

} // namespace pong
