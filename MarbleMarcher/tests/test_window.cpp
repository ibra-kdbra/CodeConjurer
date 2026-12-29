// The game in a real window. Needs a display with OpenGL 3.3; a virtual one with a software renderer is enough. The
// windows are small, because such a renderer is slow.
#include <gtest/gtest.h>

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <thread>

#include "core/camera.hpp"
#include "core/commands.hpp"
#include "core/tracer.hpp"
#include "folder.hpp"
#include "level_texts.hpp"
#include "shapes.hpp"
#include "window/game.hpp"

namespace marble {
namespace {

using testing_files::contents;
using testing_files::Folder;

constexpr std::int64_t frameTime = StepClock::second / 60 + 1;

class Window : public ::testing::Test {
protected:
    void SetUp() override {
        testing_files::write(folder / "plain.level", testing_levels::plainText);
        options.width = 320;
        options.height = 200;
        options.scale = 25;
        options.mute = true;
        options.data = folder / "data";
    }

    Game& game() {
        if (!game_) {
            game_ = std::make_unique<Game>(options);
            frames(2);  // the window system sends its first events
        }
        return *game_;
    }
    void close() { game_.reset(); }

    void frames(int count) {
        for (int i = 0; i < count; ++i) goesOn = game_->frame(frameTime);
    }
    static void push(SDL_Event event) { SDL_PushEvent(&event); }
    static void keyEvent(Uint32 type, int place) {
        SDL_Event event{};
        event.type = type;
        event.key.keysym.scancode = static_cast<SDL_Scancode>(place);
        push(event);
    }
    void press(int place) {
        keyEvent(SDL_KEYDOWN, place);
        keyEvent(SDL_KEYUP, place);
        frames(1);
    }
    void click(int button, int x = 10, int y = 10) {
        SDL_Event event{};
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = static_cast<Uint8>(button);
        event.button.x = x;
        event.button.y = y;
        push(event);
        event.type = SDL_MOUSEBUTTONUP;
        push(event);
        frames(1);
    }
    // Chooses an entry of the present page by its label.
    void choose(const std::string& label) {
        MenuFacts facts;
        const std::vector<Level>& levels = allLevels();
        facts.levels = &levels;
        facts.store = &game().store();
        facts.settings = &game().store().settings();
        facts.practice = options.practice;
        Menu copy = game().menu();
        const Layout layout = copy.arrange(320, 200, facts);
        for (const Entry& entry : layout.entries) {
            if (entry.label.substr(0, label.size()) == label) {
                click(SDL_BUTTON_LEFT, static_cast<int>(entry.box.x + entry.box.width / 2), static_cast<int>(entry.box.y + entry.box.height / 2));
                return;
            }
        }
        FAIL() << "no entry " << label;
    }
    void loseFocus() {
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        push(event);
        frames(1);
    }
    void startPlain() {  // up to GO
        options.levelFile = folder / "plain.level";
        game();
        press(place::space);
        press(place::space);
        for (int i = 0; i < 400 && game_->course()->phase() != Course::Phase::playing; ++i) frames(1);
        ASSERT_EQ(game_->course()->phase(), Course::Phase::playing);
    }

    Folder folder;
    Options options;
    std::unique_ptr<Game> game_;
    bool goesOn = true;
};

// ------------------------------------------------------------------------------------- one shape for both

// The distance function on the graphics card against the one of the simulation: many points, all levels, and moving
// landscapes at several moments.
TEST_F(Window, TheCardAndTheSimulationSeeTheSameShape) {
    testing_shapes::Dice dice(21);
    for (const Level& level : allLevels()) {
        const int moments = level.shape.moves() ? 5 : 1;
        for (int m = 0; m < moments; ++m) {
            const Landscape land = level.shape.at(m * level.shape.swingPeriod * stepsPerSecond / 5 + m * 0.37);
            std::vector<vec3> points;
            for (int i = 0; i < 4096; ++i) {
                vec3 p = i % 2 == 0 ? level.start + dice.inCube(20 * level.radius) : dice.inCube(landscapeReach(level));
                for (int k = 0; k < i % 4 * 6; ++k) {  // close to the surface it matters most
                    p = p - Solid(land).slope(p).outward * (land.landscapeDistance(p) * 0.9);
                }
                points.push_back(p);
            }
            const std::vector<float> card = game().painter().probe(land, points);
            real worst = 0;
            for (std::size_t i = 0; i < points.size(); ++i) {
                // The point itself is rounded to single precision on its way to the card.
                worst = max(worst, abs(card[i] - land.landscapeDistance(points[i])));
            }
            EXPECT_LT(worst, 0.02 * level.radius) << level.name << " at moment " << m;
        }
    }
}

TEST_F(Window, TheCardDrawsThePictureOfTheProcessor) {
    const int width = 128, height = 72;
    for (const Level& level : allLevels()) {
        Course course(level, 1, {false, std::nullopt});
        for (int i = 0; i < Course::countdownSteps + 50; ++i) course.step({});
        const Scene scene = course.picture(0.4, {level.heading / 360, 24, 14}, width, height);
        const Picture reference = tracePicture(scene, width, height, 2);
        game().painter().drawScene(scene, width, height);
        const Picture card = game().painter().readScene();
        ASSERT_EQ(card.rgb.size(), reference.rgb.size());
        double sum = 0;
        for (std::size_t i = 0; i < card.rgb.size(); ++i) sum += std::abs(card.rgb[i] - reference.rgb[i]);
        EXPECT_LT(sum / static_cast<double>(card.rgb.size()) / 255, 0.05) << level.name;
    }
}

// ----------------------------------------------------------------------------------------------- the menu

TEST_F(Window, MenuPagesOpenWithMouseAndKeys) {
    game();
    EXPECT_EQ(game().menu().page(), Page::title);
    EXPECT_FALSE(game().pointerCaught());
    choose("Settings");
    EXPECT_EQ(game().menu().page(), Page::settings);
    press(place::escape);
    EXPECT_EQ(game().menu().page(), Page::title);
    press(place::down);
    press(place::enter);
    EXPECT_EQ(game().menu().page(), Page::levels);
    press(place::escape);
    choose("Watch a landscape");
    EXPECT_EQ(game().menu().page(), Page::watch);
    frames(3);
    press(place::space);
    EXPECT_EQ(game().menu().page(), Page::title);
    EXPECT_TRUE(goesOn);
    choose("Quit");
    EXPECT_FALSE(goesOn);
}

TEST_F(Window, SettingsAreUsedAndSaved) {
    game();
    choose("Settings");
    choose("Pictures per second");
    EXPECT_TRUE(game().store().settings().frameRate);
    choose("Music");  // a click in the middle
    EXPECT_EQ(game().store().settings().music, 50);
    options.scale.reset();
    choose("Picture size");
    EXPECT_EQ(game().scenePercent(), 110);
    close();
    EXPECT_EQ(game().store().settings().music, 50);
    EXPECT_EQ(game().scenePercent(), 110);
}

TEST_F(Window, KeysCanBeChanged) {
    game();
    choose("Settings");
    choose("Change keys");
    choose("Roll ahead");
    press(place::e);
    EXPECT_TRUE(game().store().settings().keys.uses(Action::ahead, place::e));
    choose("Usual keys");
    EXPECT_EQ(game().store().settings().keys, Bindings());
}

TEST_F(Window, LockedLevelsDoNotStart) {
    options.level = 2;
    EXPECT_THROW(game(), UsageError);
    options.level = 200;
    EXPECT_THROW(game(), UsageError);
    options.level = 2;
    options.practice = true;
    ASSERT_NE(game().course(), nullptr);
    EXPECT_EQ(game().course()->number(), 2);
}

// ------------------------------------------------------------------------------------------------- playing

TEST_F(Window, ALevelIsPlayedToTheFlag) {
    startPlain();
    EXPECT_TRUE(game().pointerCaught());
    keyEvent(SDL_KEYDOWN, place::w);
    for (int i = 0; i < 300 && game().course()->phase() == Course::Phase::playing; ++i) frames(1);
    EXPECT_EQ(game().course()->phase(), Course::Phase::won);
    // A level from a file leaves no record.
    EXPECT_EQ(contents(folder / "data/records.txt"), "");
}

TEST_F(Window, TheCompleteRunContinuesWithTheNextLevel) {
    options.replay.clear();
    game();
    choose("Play");
    ASSERT_NE(game().course(), nullptr);
    EXPECT_EQ(game().course()->number(), 1);
    EXPECT_EQ(game().course()->phase(), Course::Phase::flight);
    click(SDL_BUTTON_LEFT);
    EXPECT_EQ(game().course()->phase(), Course::Phase::descent);
    click(SDL_BUTTON_LEFT);
    EXPECT_EQ(game().course()->phase(), Course::Phase::countdown);
}

TEST_F(Window, LosingTheFocusPausesAndReleasesEverything) {
    startPlain();
    keyEvent(SDL_KEYDOWN, place::a);
    frames(5);
    EXPECT_TRUE(game().heldKeys().any());
    loseFocus();
    EXPECT_EQ(game().menu().page(), Page::pause);
    EXPECT_FALSE(game().heldKeys().any());
    EXPECT_FALSE(game().pointerCaught());
    const std::int64_t clock = game().course()->clock();
    const vec3 at = game().course()->run().marble().at;
    frames(30);
    EXPECT_EQ(game().course()->clock(), clock);
    EXPECT_EQ(game().course()->run().marble().at, at);
    press(place::escape);
    EXPECT_EQ(game().menu().page(), Page::none);
    EXPECT_TRUE(game().pointerCaught());
    EXPECT_EQ(game().course()->countdown(), 0);  // the pause was short
    frames(3);
    EXPECT_GT(game().course()->clock(), clock);
}

TEST_F(Window, ContinuingAfterAPauseDoesNotTurnTheCamera) {
    startPlain();
    SDL_Event motion{};
    motion.type = SDL_MOUSEMOTION;
    motion.motion.xrel = 40;
    motion.motion.yrel = 10;
    push(motion);
    frames(1);
    const double turned = game().mouseTurn().headingTurns();
    const double pitch = game().mouseTurn().pitch();
    EXPECT_NEAR(turned * 2 * 3.14159265358979, 0.2, 1e-9);
    click(SDL_BUTTON_MIDDLE);
    EXPECT_EQ(game().menu().page(), Page::pause);
    motion.motion.xrel = 500;  // on the way to an entry
    push(motion);
    frames(130);
    press(place::escape);
    EXPECT_EQ(game().mouseTurn().headingTurns(), turned);
    EXPECT_EQ(game().mouseTurn().pitch(), pitch);
    EXPECT_EQ(game().course()->countdown(), 1);  // more than two seconds
}

TEST_F(Window, ThePointerIsFreeOnThePagesBetweenTheLevels) {
    startPlain();
    for (const Page page : {Page::interlude, Page::finale, Page::pause}) {
        game().showPage(Page::none);
        frames(1);
        EXPECT_TRUE(game().pointerCaught());
        game().showPage(page);
        frames(1);
        EXPECT_FALSE(game().pointerCaught());
    }
    choose("Quit to the menu");
    EXPECT_EQ(game().course(), nullptr);
    EXPECT_EQ(game().menu().page(), Page::title);
}

TEST_F(Window, RestartWithKeyAndRightButton) {
    startPlain();
    frames(5);
    press(place::r);
    EXPECT_EQ(game().course()->phase(), Course::Phase::countdown);  // at once
    EXPECT_EQ(game().course()->attempts(), 2);
    click(SDL_BUTTON_RIGHT);
    EXPECT_EQ(game().course()->attempts(), 3);
}

TEST_F(Window, TheWheelChangesTheDistanceOfTheCamera) {
    startPlain();
    const double before = game().cameraDistance();
    SDL_Event event{};
    event.type = SDL_MOUSEWHEEL;
    event.wheel.y = 2;
    push(event);
    frames(1);
    EXPECT_LT(game().cameraDistance(), before);
    for (int i = 0; i < 50; ++i) push(event);
    frames(1);
    EXPECT_GE(game().cameraDistance(), 5);
}

TEST_F(Window, HoldingTheButtonHurriesTheFlight) {
    options.level = 1;
    game();
    ASSERT_EQ(game().course()->phase(), Course::Phase::flight);
    SDL_Event event{};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = SDL_BUTTON_LEFT;
    push(event);
    int needed = 0;
    for (; game().course()->phase() == Course::Phase::flight && needed < 400; ++needed) frames(1);
    EXPECT_LT(needed, Course::flightSteps / Course::hurry + 60);
    event.type = SDL_MOUSEBUTTONUP;
    push(event);
    frames(1);
    EXPECT_EQ(game().course()->phase(), Course::Phase::descent);  // letting go after a long time is no click
}

TEST_F(Window, TricksNeedAllLevelsOrPractice) {
    options.level = 1;
    game();
    press(place::f1 + 3);
    EXPECT_TRUE(game().course()->counts());
    close();
    options.practice = true;
    game();
    press(place::f1 + 3);
    EXPECT_FALSE(game().course()->counts());
}

// ------------------------------------------------------------------------------------- windows and graphics

TEST_F(Window, EverySizeOfTheWindowIsDrawn) {
    game();
    for (const auto& [w, h] : {std::pair{320, 180}, {400, 100}, {200, 400}, {1000, 250}, {320, 200}}) {
        SDL_SetWindowSize(game().window(), w, h);
        frames(4);
        int dw = 0, dh = 0;
        SDL_GL_GetDrawableSize(game().window(), &dw, &dh);
        const Picture picture = game().painter().readWindow(dw, dh);
        // The title is written in it.
        int bright = 0;
        for (std::size_t i = 0; i < picture.rgb.size(); i += 3) bright += picture.rgb[i] > 220 && picture.rgb[i + 2] < 140;
        EXPECT_GT(bright, 20) << dw << "x" << dh;
    }
}

TEST_F(Window, ANewGraphicsContextShowsTheSamePicture) {
    startPlain();
    game().showPage(Page::pause);  // so that nothing moves
    frames(2);
    const Picture before = game().painter().readScene();
    game().rebuildGraphics();
    frames(1);
    const Picture after = game().painter().readScene();
    EXPECT_EQ(before.rgb, after.rgb);
}

TEST_F(Window, AResizedPauseIsDrawnAgain) {
    startPlain();
    game().showPage(Page::pause);
    frames(2);
    const int before = game().painter().readScene().width;
    SDL_SetWindowSize(game().window(), 480, 200);
    frames(4);
    EXPECT_GT(game().painter().readScene().width, before);
}

TEST_F(Window, AThousandRestartsNeedNoMoreMemory) {
    startPlain();
    const auto memory = [] {
        long pages = 0, resident = 0;
        std::ifstream("/proc/self/statm") >> pages >> resident;
        return resident * 4;  // kB
    };
    for (int i = 0; i < 10; ++i) press(place::r);
    const long before = memory();
    for (int i = 0; i < 1000; ++i) {
        keyEvent(SDL_KEYDOWN, place::r);
        keyEvent(SDL_KEYUP, place::r);
        if (i % 25 == 0) frames(1);
    }
    frames(5);
    EXPECT_LT(memory() - before, 20000);
}

// --------------------------------------------------------------------------------------------- the program

struct Ended {
    int status;
    std::string out, err;
    double seconds;  // from the signal, or from the start
};

Ended runProgram(const Folder& folder, std::vector<std::string> words, int signalAfterMilliseconds = 0, int signal = 0) {
    const std::string out = folder / "out", err = folder / "err";
    const pid_t child = fork();
    if (child == 0) {
        dup2(open(out.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644), 1);
        dup2(open(err.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644), 2);
        setenv("XDG_DATA_HOME", (folder / "share").c_str(), 1);
        words.insert(words.begin(), MARBLE_PROGRAM);
        std::vector<char*> arguments;
        for (std::string& word : words) arguments.push_back(word.data());
        arguments.push_back(nullptr);
        execv(MARBLE_PROGRAM, arguments.data());
        _exit(127);
    }
    if (signal != 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(signalAfterMilliseconds));
        kill(child, signal);
    }
    const auto begin = std::chrono::steady_clock::now();
    int status = 0;
    waitpid(child, &status, 0);
    const std::chrono::duration<double> passed = std::chrono::steady_clock::now() - begin;
    return {WIFEXITED(status) ? WEXITSTATUS(status) : 1000 + status, contents(out), contents(err), passed.count()};
}

TEST_F(Window, TheProgramEndsWithStatusZeroAfterASignal) {
    for (const int signal : {SIGINT, SIGTERM}) {
        const Ended ended = runProgram(folder, {"--size", "320x180", "--scale", "25", "--mute"}, 3000, signal);
        EXPECT_EQ(ended.status, 0) << ended.err;
        EXPECT_EQ(ended.err, "");
        EXPECT_LT(ended.seconds, 5);  // one second is wanted; a busy computer may need longer
    }
}

TEST_F(Window, WithoutASoundDeviceTheGameGoesOn) {
    setenv("SDL_AUDIODRIVER", "nothing-like-this", 1);
    const Ended ended = runProgram(folder, {"--size", "320x180", "--scale", "25"}, 3000, SIGTERM);
    unsetenv("SDL_AUDIODRIVER");
    EXPECT_EQ(ended.status, 0);
    EXPECT_EQ(std::count(ended.err.begin(), ended.err.end(), '\n'), 1) << ended.err;
    EXPECT_NE(ended.err.find("no sound"), std::string::npos) << ended.err;
}

TEST_F(Window, ARecordedAttemptCanBeWatchedAndCalculated) {
    options.levelFile = folder / "plain.level";
    options.record = folder / "attempt";
    startPlain();
    keyEvent(SDL_KEYDOWN, place::w);
    for (int i = 0; i < 300 && game().course()->phase() == Course::Phase::playing; ++i) frames(1);
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    push(quit);
    EXPECT_EQ(game().run(), 0);
    close();
    const Replay replay = Replay::readFile(folder / "attempt");
    ASSERT_TRUE(replay.result.has_value());
    const Ended headless = runProgram(folder, {"--replay", folder / "attempt", "--level-file", folder / "plain.level", "--headless"});
    EXPECT_EQ(headless.status, 0) << headless.err;

    options.record.clear();
    options.replay = folder / "attempt";
    game();
    ASSERT_TRUE(game().course()->watching());
    for (int i = 0; i < 1000 && game().course()->phase() != Course::Phase::won; ++i) frames(1);
    EXPECT_EQ(game().course()->clock(), replay.result);
}

TEST_F(Window, NothingPlayedLeavesNoFile) {
    options.record = folder / "attempt";
    game();
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    push(quit);
    EXPECT_EQ(game().run(), 0);
    EXPECT_EQ(contents(folder / "attempt"), "");
}

}  // namespace
}  // namespace marble
