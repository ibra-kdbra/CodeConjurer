// The real window, controller and sound code of the program, with the drivers of SDL that need no devices.
#include "sdl_app.h"

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <optional>
#include <thread>

using namespace pong;
using Screen = Game::Screen;

namespace {

class Window : public testing::Test {
protected:
    void SetUp() override {
        setenv("SDL_VIDEODRIVER", "dummy", 1);
        setenv("SDL_AUDIODRIVER", "dummy", 1);
        setenv("SDL_RENDER_DRIVER", "software", 1);
        setenv("SDL_FRAMEBUFFER_ACCELERATION", "0", 1);
        setenv("SDL_RENDER_VSYNC", "0", 1); // SDL would imitate a display with 60 pictures per second
        setenv("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1", 1); // no window has the focus here
        options.game.seed = 7;
        options.game.points = 2;
    }

    void open() {
        app.emplace(options);
        ASSERT_EQ(app->open(), "");
    }

    void push(Uint32 type, SDL_Keycode key, Uint8 repeat = 0) {
        SDL_Event event{};
        event.type = type;
        event.key.keysym.sym = key;
        event.key.repeat = repeat;
        ASSERT_EQ(SDL_PushEvent(&event), 1);
    }

    void tap(SDL_Keycode key) {
        push(SDL_KEYDOWN, key);
        push(SDL_KEYUP, key);
        app->handleEvents();
    }

    void pushWindowEvent(Uint8 what) {
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.windowID = SDL_GetWindowID(app->window());
        event.window.event = what;
        ASSERT_EQ(SDL_PushEvent(&event), 1);
        app->handleEvents();
    }

    void movePointer(int y, int movement) {
        SDL_Event event{};
        event.type = SDL_MOUSEMOTION;
        event.motion.y = y;
        event.motion.yrel = movement;
        ASSERT_EQ(SDL_PushEvent(&event), 1);
        app->handleEvents();
    }

    // Plays and draws until the game is in this state.
    void goTo(Screen screen) {
        for (int i = 0; i < 5000 && app->game().screen() != screen; ++i) {
            if (screen == Screen::Paused && app->game().screen() == Screen::Rally) {
                tap(SDLK_p);
            } else if (app->game().screen() != Screen::Rally) {
                tap(SDLK_SPACE);
            }
            app->advance(0.05);
            app->draw();
        }
        ASSERT_EQ(app->game().screen(), screen);
    }

    double right() const { return app->game().match().paddle(Side::Right); }

    Options options;
    std::optional<SdlApp> app;
};

} // namespace

TEST_F(Window, ThreeHundredPictures) {
    open();
    EXPECT_TRUE(app->draw());
    EXPECT_FALSE(app->draw()) << "the same picture is not painted again";
    goTo(Screen::Rally);
    int pictures = 0;
    for (int i = 0; pictures < 300 && i < 3000; ++i) {
        app->handleEvents();
        app->advance(1.0 / 60);
        pictures += app->draw();
        ASSERT_EQ(app->error(), "");
        if (app->game().screen() != Screen::Rally) {
            tap(SDLK_SPACE);
        }
    }
    EXPECT_EQ(pictures, 300);
}

TEST_F(Window, ThePixelsAreRight) {
    open();
    goTo(Screen::Waiting);
    movePointer(360 + 90, 1); // 60 units below the middle, because the window is 1.5 times as large as the field
    app->advance(0.1);
    ASSERT_TRUE(app->draw());
    std::vector<Uint32> pixels(960 * 720);
    ASSERT_EQ(SDL_RenderReadPixels(SDL_GetRenderer(app->window()), nullptr, SDL_PIXELFORMAT_ARGB8888, pixels.data(), 960 * 4),
              0);
    const auto isWhite = [&](double x, double y) {
        return pixels[static_cast<std::size_t>(y * 1.5) * 960 + static_cast<std::size_t>(x * 1.5)] == 0xffffffff;
    };
    EXPECT_TRUE(isWhite(320, 240)) << "ball";
    EXPECT_FALSE(isWhite(328, 240));
    EXPECT_TRUE(isWhite(45, 212));
    EXPECT_FALSE(isWhite(45, 208));
    EXPECT_FALSE(isWhite(55, 240));
    EXPECT_TRUE(isWhite(595, 272)) << "the right paddle has followed the pointer";
    EXPECT_FALSE(isWhite(595, 268));
    EXPECT_FALSE(isWhite(585, 300));
}

TEST_F(Window, ClosingInEveryState) {
    open();
    app.reset();
    const int allocations = SDL_GetNumAllocations();
    for (const Screen screen : {Screen::Title, Screen::Waiting, Screen::Rally, Screen::Paused, Screen::Over}) {
        for (const bool withKey : {false, true}) {
            open();
            goTo(screen);
            if (withKey) {
                push(SDL_KEYDOWN, SDLK_ESCAPE);
            } else {
                SDL_Event event{};
                event.type = SDL_QUIT;
                ASSERT_EQ(SDL_PushEvent(&event), 1);
            }
            const volatile std::sig_atomic_t stop = 0;
            EXPECT_EQ(app->run(stop), 0);
            app.reset();
            EXPECT_EQ(SDL_WasInit(0), 0U) << "everything is closed";
            EXPECT_EQ(SDL_GetNumAllocations(), allocations) << "and nothing is forgotten";
        }
    }
    // Opened and closed without a single picture, and never opened at all.
    open();
    app.reset();
    app.emplace(options);
    app.reset();
}

TEST_F(Window, ASignalEndsTheLoop) {
    open();
    const volatile std::sig_atomic_t stop = 1;
    EXPECT_EQ(app->run(stop), 0);
}

TEST_F(Window, OtherSizesAndThePointer) {
    open();
    goTo(Screen::Waiting);
    for (const auto& [width, height] : std::vector<std::pair<int, int>>{{640, 480}, {1000, 1000}, {1600, 500}, {330, 900}}) {
        SDL_SetWindowSize(app->window(), width, height);
        app->handleEvents();
        ASSERT_TRUE(app->draw());
        const PixelBox field = fitField(width, height);
        ASSERT_EQ(app->field(), field);
        for (const double y : {30.0, 100.0, 240.0, 450.0}) {
            movePointer(static_cast<int>(field.y + y / 480 * field.height), 1);
            app->advance(0.01);
            EXPECT_NEAR(right(), y, 480.0 / field.height + 1e-9);
        }
        movePointer(0, -1);
        app->advance(0.01);
        EXPECT_DOUBLE_EQ(right(), 30);
        movePointer(height - 1, 1);
        app->advance(0.01);
        EXPECT_DOUBLE_EQ(right(), 450);
    }
}

TEST_F(Window, TextsCanBeReadInTheSmallestWindow) {
    open();
    int width = 0;
    int height = 0;
    SDL_GetWindowMinimumSize(app->window(), &width, &height);
    const double scale = fitField(width, height).width / kFieldWidth;
    for (const Label& label : compose(app->game()).labels) {
        EXPECT_GE(label.size * scale, 1) << label.text << ": a dot of a letter needs a pixel";
    }
}

TEST_F(Window, TheFirstPlaceOfThePointerIsNoInput) {
    open();
    goTo(Screen::Waiting);
    movePointer(100, 0);
    app->advance(0.1);
    EXPECT_DOUBLE_EQ(right(), 240);
}

TEST_F(Window, KeysAndTheirRepetition) {
    options.game.control = Control::Keyboard;
    options.game.twoPlayers = true;
    open();
    push(SDL_KEYDOWN, SDLK_SPACE);
    for (int i = 0; i < 20; ++i) {
        push(SDL_KEYDOWN, SDLK_SPACE, 1);
    }
    push(SDL_KEYDOWN, SDLK_m);
    push(SDL_KEYDOWN, SDLK_m, 1);
    push(SDL_KEYDOWN, SDLK_UP);
    push(SDL_KEYDOWN, SDLK_s);
    app->handleEvents();
    EXPECT_EQ(app->game().screen(), Screen::Waiting);
    EXPECT_FALSE(app->game().hasSound());
    app->advance(0.1);
    EXPECT_NEAR(right(), 240 - 50, 1e-6);
    EXPECT_NEAR(app->game().match().paddle(Side::Left), 240 + 50, 1e-6);

    // A repetition is no press, even if the game has not seen the press, for example because it went to another window.
    push(SDL_KEYUP, SDLK_m);
    push(SDL_KEYDOWN, SDLK_m, 1);
    app->handleEvents();
    EXPECT_FALSE(app->game().hasSound());

    // On a Russian keyboard the key W sends another letter, but it is at the same place.
    push(SDL_KEYUP, SDLK_s);
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = 0x446;
    event.key.keysym.scancode = SDL_SCANCODE_W;
    ASSERT_EQ(SDL_PushEvent(&event), 1);
    app->handleEvents();
    app->advance(0.1);
    EXPECT_NEAR(app->game().match().paddle(Side::Left), 240, 1e-6);
}

TEST_F(Window, FullScreenOncePerKeyPress) {
    open();
    const auto isFull = [&] {
        return (SDL_GetWindowFlags(app->window()) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
    };
    EXPECT_FALSE(isFull());
    push(SDL_KEYDOWN, SDLK_F11);
    app->handleEvents();
    EXPECT_TRUE(isFull());
    for (int i = 0; i < 5; ++i) {
        push(SDL_KEYDOWN, SDLK_F11, 1);
        app->handleEvents();
        EXPECT_TRUE(isFull());
    }
    push(SDL_KEYUP, SDLK_F11);
    tap(SDLK_F11);
    EXPECT_FALSE(isFull());
    app.reset();

    options.game.fullScreen = true;
    open();
    EXPECT_TRUE(isFull());
}

TEST_F(Window, LossOfTheFocusPauses) {
    open();
    pushWindowEvent(SDL_WINDOWEVENT_FOCUS_LOST);
    EXPECT_EQ(app->game().screen(), Screen::Title);
    goTo(Screen::Rally);
    pushWindowEvent(SDL_WINDOWEVENT_FOCUS_LOST);
    EXPECT_EQ(app->game().screen(), Screen::Paused);
}

TEST_F(Window, AKeyHeldWhileTheFocusReturnsIsNoPress) {
    options.game.control = Control::Keyboard;
    open();
    goTo(Screen::Rally);
    // With times of its own, so that a busy computer has no influence.
    const auto addKey = [&](Uint32 type, SDL_Keycode key, Uint32 milliseconds, Uint8 repeat = 0) {
        SDL_Event event{};
        event.type = type;
        event.key.timestamp = milliseconds;
        event.key.keysym.sym = key;
        event.key.repeat = repeat;
        ASSERT_EQ(SDL_PeepEvents(&event, 1, SDL_ADDEVENT, 0, 0), 1);
    };
    const auto addFocus = [&](Uint8 what, Uint32 milliseconds) {
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.timestamp = milliseconds;
        event.window.windowID = SDL_GetWindowID(app->window());
        event.window.event = what;
        ASSERT_EQ(SDL_PeepEvents(&event, 1, SDL_ADDEVENT, 0, 0), 1);
    };
    addFocus(SDL_WINDOWEVENT_FOCUS_LOST, 5000);
    addFocus(SDL_WINDOWEVENT_FOCUS_GAINED, 7000);
    // The repetition of the system, which SDL does not recognize any more.
    for (const SDL_Keycode key : {SDLK_SPACE, SDLK_F11, SDLK_m, SDLK_ESCAPE, SDLK_UP}) {
        addKey(SDL_KEYDOWN, key, 7040);
        addKey(SDL_KEYDOWN, key, 7080, 1);
    }
    app->handleEvents();
    EXPECT_EQ(app->game().screen(), Screen::Paused);
    EXPECT_FALSE(app->game().isFullScreen());
    EXPECT_TRUE(app->game().hasSound());
    EXPECT_FALSE(app->game().wantsToQuit());

    addKey(SDL_KEYUP, SDLK_SPACE, 7400);
    addKey(SDL_KEYDOWN, SDLK_SPACE, 7500);
    app->handleEvents();
    EXPECT_EQ(app->game().screen(), Screen::Rally);
    app->advance(0.1);
    EXPECT_NEAR(right(), 240 - 50, 1e-6) << "a paddle still follows a key that is held";
}

TEST_F(Window, ThePointerIsHiddenDuringTheGameOnly) {
    open();
    EXPECT_EQ(SDL_ShowCursor(SDL_QUERY), SDL_ENABLE);
    goTo(Screen::Rally);
    app->handleEvents();
    EXPECT_EQ(SDL_ShowCursor(SDL_QUERY), SDL_DISABLE);
    tap(SDLK_p);
    EXPECT_EQ(SDL_ShowCursor(SDL_QUERY), SDL_ENABLE);
}

TEST_F(Window, AThousandPointsNeedNoMoreMemory) {
    open();
    SDL_SetWindowSize(app->window(), 320, 240); // painted faster
    const auto play = [&](int points) {
        long pictures = 0;
        for (int given = 0; given < points;) {
            app->handleEvents();
            if (app->game().screen() != Screen::Rally) {
                push(SDL_KEYDOWN, SDLK_SPACE);
                push(SDL_KEYUP, SDLK_SPACE);
            }
            const Match& match = app->game().match();
            const int before = match.score(Side::Left) + match.score(Side::Right);
            app->advance(0.1);
            given += match.score(Side::Left) + match.score(Side::Right) > before;
            pictures += app->draw();
        }
        return pictures;
    };
    play(20); // everything that is made once
    const int before = SDL_GetNumAllocations();
    EXPECT_GT(play(1000), 1000);
    // Textures, surfaces and events of SDL are all counted here. A few events may still be on their way.
    EXPECT_LE(SDL_GetNumAllocations(), before + 10);
}

TEST_F(Window, TheLoopRunsInRealTime) {
    open();
    goTo(Screen::Rally);
    const long before = app->game().steps();
    volatile std::sig_atomic_t stop = 0;
    const auto begin = std::chrono::steady_clock::now();
    std::thread later([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        SDL_Event event{};
        event.type = SDL_QUIT;
        SDL_PushEvent(&event);
    });
    EXPECT_EQ(app->run(stop), 0);
    later.join();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    const long steps = app->game().steps() - before;
    // On a busy computer the game may be slower than the clock, but never faster.
    EXPECT_LE(steps, seconds * 240 + 1);
    EXPECT_GT(steps, 0);
}

TEST_F(Window, ABusyComputerDoesNotMakeTheGameJump) {
    static constexpr double kBusy = 0.6; // seconds
    open();
    goTo(Screen::Rally);
    const long before = app->game().steps();
    // The change to the full screen makes SDL send events from inside the loop. The first one keeps it waiting.
    bool wasBusy = false;
    const SDL_EventFilter waitOnce = [](void* done, SDL_Event* event) {
        if (event->type == SDL_WINDOWEVENT && !*static_cast<bool*>(done)) {
            *static_cast<bool*>(done) = true;
            std::this_thread::sleep_for(std::chrono::duration<double>(kBusy));
        }
        return 1;
    };
    push(SDL_KEYDOWN, SDLK_F11);
    SDL_AddEventWatch(waitOnce, &wasBusy);
    std::thread later([] {
        std::this_thread::sleep_for(std::chrono::duration<double>(kBusy + 0.2));
        SDL_Event event{};
        event.type = SDL_QUIT;
        SDL_PushEvent(&event);
    });
    const auto begin = std::chrono::steady_clock::now();
    const volatile std::sig_atomic_t stop = 0;
    EXPECT_EQ(app->run(stop), 0);
    later.join();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    SDL_DelEventWatch(waitOnce, &wasBusy);
    ASSERT_TRUE(wasBusy) << "the test itself works";
    const long steps = app->game().steps() - before;
    EXPECT_GT(steps, 0);
    EXPECT_LE(steps, (seconds - kBusy + 0.1) * 240 + 1) << "no more than a tenth of a second is caught up";
}

#if SDL_VERSION_ATLEAST(2, 0, 14)

namespace {

class Pad : public Window {
protected:
    // Controllers have to be there before the program looks for them.
    int attach(SDL_JoystickType type) {
        SDL_SetMainReady();
        EXPECT_EQ(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER), 0);
        return SDL_JoystickAttachVirtual(type, type == SDL_JOYSTICK_TYPE_GAMECONTROLLER ? SDL_CONTROLLER_AXIS_MAX : 2,
                                         type == SDL_JOYSTICK_TYPE_GAMECONTROLLER ? SDL_CONTROLLER_BUTTON_MAX : 4, 1);
    }

    void moveFor(double seconds) {
        SDL_JoystickUpdate();
        app->handleEvents();
        app->advance(seconds);
    }
};

} // namespace

TEST_F(Pad, PlaysWithStickCrossAndButtons) {
    for (const SDL_JoystickType type : {SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_JOYSTICK_TYPE_ARCADE_STICK}) {
        const bool isPad = type == SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        const int number = attach(type);
        ASSERT_GE(number, 0) << SDL_GetError();
        options.game.control = Control::Joystick;
        options.controller = number;
        open();
        SDL_Joystick* device = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(number));
        ASSERT_NE(device, nullptr);

        ASSERT_EQ(SDL_JoystickSetVirtualButton(device, 0, 1), 0);
        moveFor(0);
        EXPECT_EQ(app->game().screen(), Screen::Waiting);
        SDL_JoystickSetVirtualButton(device, 0, 0);

        SDL_JoystickSetVirtualAxis(device, 1, 32767);
        moveFor(0.2);
        EXPECT_NEAR(right(), 340, 1e-6) << "full speed down";
        SDL_JoystickSetVirtualAxis(device, 1, -3000);
        moveFor(0.2);
        EXPECT_NEAR(right(), 340, 1e-6) << "dead zone";
        SDL_JoystickSetVirtualAxis(device, 1, 0);
        const auto cross = [&](bool down) {
            if (isPad) {
                SDL_JoystickSetVirtualButton(device, SDL_CONTROLLER_BUTTON_DPAD_UP, down ? 1 : 0);
            } else {
                SDL_JoystickSetVirtualHat(device, 0, down ? SDL_HAT_UP : SDL_HAT_CENTERED);
            }
        };
        cross(true);
        moveFor(0.2);
        EXPECT_NEAR(right(), 240, 1e-6);
        EXPECT_EQ(app->game().screen(), Screen::Waiting) << "the cross does not serve";
        cross(false);
        SDL_JoystickSetVirtualButton(device, 1, 1);
        moveFor(0);
        EXPECT_EQ(app->game().screen(), Screen::Rally) << "any button serves";

        ASSERT_EQ(SDL_JoystickDetachVirtual(number), 0);
        moveFor(0);
        EXPECT_EQ(app->game().screen(), Screen::Paused);
        EXPECT_TRUE(app->game().isControllerLost());
        ASSERT_GE(attach(type), 0);
        moveFor(0);
        EXPECT_FALSE(app->game().isControllerLost());
        EXPECT_EQ(app->game().control(), Control::Joystick);
        app.reset();
        SDL_Quit();
    }
}

TEST_F(Pad, MissingControllers) {
    options.game.control = Control::Joystick;
    const int number = attach(SDL_JOYSTICK_TYPE_GAMECONTROLLER);
    ASSERT_GE(number, 0);
    options.controller = number + 1;
    app.emplace(options);
    EXPECT_NE(app->open().find("there is no controller " + std::to_string(number + 1)), std::string::npos);
}

#endif
