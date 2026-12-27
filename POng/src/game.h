// What happens between the start and the end of the program: title, serves, pause, end, and what every key does in
// each of these states. It knows neither a window nor a clock.
#pragma once

#include "match.h"
#include "robot.h"

#include <cstdint>
#include <optional>
#include <set>

namespace pong {

enum class Control { Mouse, Keyboard, Joystick };

struct GameSettings {
    Control control = Control::Mouse;
    bool twoPlayers = false;
    Level level = Level::Normal;
    int points = 5;
    std::uint64_t seed = 0;
    bool sound = true;
    bool fullScreen = false;
};

enum class Key { Go, Pause, Sound, FullScreen, Quit, LeftUp, LeftDown, RightUp, RightDown };

class Game {
public:
    enum class Screen { Title, Waiting, Rally, Paused, Over };

    explicit Game(const GameSettings& settings);

    // Keys act once, when they go down. A second press() without release() is the repetition of a held key.
    void press(Key key);
    void release(Key key);

    // The pointer, with the height in the field. Only for the control with the mouse.
    void pointAt(double y);

    // The stick from -1 (up) to 1, and the cross as -1, 0 or 1. Only for the control with a controller.
    void moveStick(double axis, int cross);
    void pressButton();
    void controllerLost();
    void controllerBack();

    void focusLost();

    // Puts a paddle where the simulation wants it. The left one is taken from the computer for the rest of the game.
    void place(Side side, double y);

    // One step of the rules. Does nothing unless the game is running.
    Match::Events step();

    Screen screen() const;
    const Match& match() const { return match_; }
    const GameSettings& settings() const { return settings_; }
    Control control() const { return control_; } // the mouse can take over from a lost controller
    long steps() const { return steps_; }
    bool isMoving() const; // false while step() has no effect
    bool isControllerLost() const { return isControllerLost_; }
    bool hasSound() const { return hasSound_; }
    bool isFullScreen() const { return isFullScreen_; }
    void setFullScreen(bool on) { isFullScreen_ = on; } // if the display refused the change
    bool wantsToQuit() const { return wantsToQuit_; }

private:
    void go();
    void useMouse();
    PaddleOrder orderFor(Side side);
    double keys(Key up, Key down) const;

    GameSettings settings_;
    Match match_;
    Robot robot_;
    Control control_;
    std::set<Key> held_;
    std::optional<double> leftPlace_;
    std::optional<double> rightPlace_;
    double stick_ = 0;
    bool hasStarted_ = false;
    bool isPaused_ = false;
    bool isControllerLost_ = false;
    bool hasSound_;
    bool isFullScreen_;
    bool wantsToQuit_ = false;
    long steps_ = 0;
};

// The part of the greatest speed for a position of the stick. Small deflections are only wear or noise.
double stickSpeed(double axis);

} // namespace pong
