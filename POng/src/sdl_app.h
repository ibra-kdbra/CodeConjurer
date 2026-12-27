// The window, the controller and the sound device. Everything the player sees comes from compose(), and everything he
// does goes to Game.
#pragma once

#include "clock.h"
#include "options.h"
#include "tones.h"
#include "view.h"

#include <SDL.h>

#include <csignal>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if !SDL_VERSION_ATLEAST(2, 0, 10)
#error "POng needs SDL 2.0.10 or newer"
#endif

namespace pong {

class SdlApp {
public:
    explicit SdlApp(const Options& options);
    ~SdlApp();
    SdlApp(const SdlApp&) = delete;
    SdlApp& operator=(const SdlApp&) = delete;

    // Opens everything. Returns why it is not possible, or an empty text.
    std::string open();

    // The loop of the game. Ends when the player wants it or when `stop` is set; returns the exit status.
    int run(const volatile std::sig_atomic_t& stop);

    // The parts of the loop.
    void handleEvents();
    void advance(double seconds); // plays the steps of this time
    bool draw(); // false if the window already shows this picture

    const Game& game() const { return game_; }
    const PixelBox& field() const { return field_; }
    const std::string& error() const { return error_; } // of draw()
    SDL_Window* window() const { return window_.get(); }

private:
    struct Closer {
        void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
        void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
        void operator()(SDL_GameController* pad) const { SDL_GameControllerClose(pad); }
        void operator()(SDL_Joystick* stick) const { SDL_JoystickClose(stick); }
    };
    struct Box {
        Shade shade;
        PixelBox place;
        bool operator==(const Box& other) const { return shade == other.shade && place == other.place; }
    };

    void handle(const SDL_Event& event);
    void openSound();
    void closeSound();
    bool openController(int number);
    void readController();
    void followGame(); // full screen, pointer and sound device as the game wants them
    void waitForNextPicture(bool hasDrawn);

    Options options_;
    Game game_;
    StepClock clock_;
    Mixer mixer_;
    std::unique_ptr<SDL_Window, Closer> window_;
    std::unique_ptr<SDL_Renderer, Closer> renderer_;
    std::unique_ptr<SDL_GameController, Closer> pad_; // a controller whose buttons SDL knows ...
    std::unique_ptr<SDL_Joystick, Closer> stick_; // ... or any other one
    SDL_JoystickID controllerId_ = -1;
    SDL_AudioDeviceID sound_ = 0;
    bool hasTriedSound_ = false;
    bool isFullScreen_ = false;
    bool isPointerHidden_ = false;
    bool hasLostFocus_ = false; // at least once
    std::optional<Uint32> focusReturned_; // milliseconds, the clock of the events
    bool mustDraw_ = true;
    PixelBox field_;
    std::vector<Box> picture_; // what the window shows
    double nextPicture_ = 0; // seconds
    std::string error_;
};

} // namespace pong
