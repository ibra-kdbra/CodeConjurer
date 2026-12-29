// The game in its window: events, steps, pictures.
#pragma once

#include <SDL.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/controls.hpp"
#include "core/course.hpp"
#include "core/menu.hpp"
#include "core/options.hpp"
#include "core/pacing.hpp"
#include "core/store.hpp"
#include "core/tricks.hpp"
#include "window/painter.hpp"
#include "window/speaker.hpp"

namespace marble {

class Game {
public:
    // Opens the window. Throws WindowError if that is impossible, UsageError if the options ask for a locked level.
    explicit Game(const Options& options);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Runs until the player quits. Returns the exit status.
    int run();
    // One picture after `nanoseconds` of real time. Returns false when the program should end.
    bool frame(std::int64_t nanoseconds);

    // For the tests.
    const Menu& menu() const { return menu_; }
    const Course* course() const { return course_ ? &*course_ : nullptr; }
    const Store& store() const { return store_; }
    Painter& painter() { return *painter_; }
    SDL_Window* window() { return window_; }
    const HeldKeys& heldKeys() const { return held_; }
    const MouseTurn& mouseTurn() const { return turn_; }
    int scenePercent() const;
    void rebuildGraphics();   // new context, as after a loss
    void showPage(Page page) { menu_.replace(page); }
    bool pointerCaught() const { return pointerCaught_; }
    double cameraDistance() const { return distance_; }

private:
    struct Note {
        std::string text;
        int steps;     // how long it is still shown
    };
    struct SizePair {
        int width, height;
    };

    void openWindow();
    void makeContext();
    void handleEvents();
    void handle(const SDL_Event& event);
    void keyDown(int place, bool repeated);
    void mouseDown(int button, int x, int y);
    void mouseUp(int button);
    void wheel(int clicks);
    void controllerButton(int button, bool down);
    void answer(const Menu::Answer& answer);
    void step();
    void obeyNews(const Course::News& news);
    void draw();
    Scene backgroundScene(double part, int width, int height) const;

    void startLevel(int number, bool flight, std::optional<Replay> replay = std::nullopt);
    void restartLevel();
    void nextLevel();
    void leaveLevel(Page page);
    void pause();
    void resume();
    void catchPointer();
    void useSettings(const Settings& settings);
    void setFullScreen(bool on);
    void note(const std::string& text, int seconds = 10);
    void collectMessages();
    MenuFacts menuFacts() const;
    bool open(int number) const { return options_.practice || store_.unlocked(number, levels_); }
    bool tricksAllowed() const { return options_.practice || store_.allFinished(levels_); }
    bool playing() const { return course_ && menu_.page() == Page::none; }
    Course::Looking looking() const;
    int firstUnfinished() const;
    SizePair drawableSize() const;
    static std::string keyName(int place);

    Options options_;
    std::vector<Level> levels_;
    std::optional<Level> fileLevel_;
    Store store_;

    SDL_Window* window_ = nullptr;
    SDL_GLContext context_ = nullptr;
    Gl gl_;
    std::unique_ptr<Painter> painter_;
    std::unique_ptr<Speaker> speaker_;
    SDL_GameController* controller_ = nullptr;

    Menu menu_;
    Overlay overlay_;
    StepClock clock_;
    Resolution resolution_;
    HeldKeys held_;
    MouseTurn turn_;
    double distance_ = 14;
    Tricks tricks_;
    std::optional<Course> course_;

    bool completeRun_ = false;      // the next level follows by itself
    std::int64_t runSteps_ = 0;     // sum of the finished levels of this run
    std::optional<bool> record_;
    std::optional<Replay> lastAttempt_;
    std::vector<Note> notes_;
    bool notSaved_ = false;   // a record could not be written

    bool quit_ = false;
    bool fullScreen_ = false;
    std::optional<int> scaleForNow_;
    bool pointerCaught_ = false;
    int buttonHeld_ = -1;           // steps since the left button went down, -1: it is up
    bool skip_ = false;
    int pausedSteps_ = 0;
    std::int64_t steps_ = 0;        // since the start of the program
    int levelSteps_ = 0;            // since the level was opened
    bool sceneCurrent_ = false;     // the picture of a paused game need not be drawn again
    SizePair sceneSize_{0, 0};
    double pictureSeconds_ = 1.0 / 60;
};

}  // namespace marble
