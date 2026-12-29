#include "window/game.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>

#include "core/commands.hpp"
#include "core/display.hpp"
#include "core/lines.hpp"
#include "core/version.hpp"
#include "window/icon.hpp"

namespace marble {
namespace {

constexpr int smallestWidth = 320;
constexpr int smallestHeight = 180;
constexpr int levelsPerTune = 3;
constexpr int stepsPerRound = 50 * stepsPerSecond;  // of the camera behind the menu
constexpr int longestClick = 15;                    // steps; a longer press is a hurry, not a click

std::string folderFor(const Options& options) { return options.data.empty() ? usualDataFolder() : options.data; }

}  // namespace

Game::Game(const Options& options)
    : options_(options), levels_(allLevels()),
      store_(folderFor(options), options.practice ? Store::Access::readOnly : Store::Access::full) {
    std::optional<Replay> replay;
    if (!options_.replay.empty()) {
        replay = Replay::readFile(options_.replay);
    }
    if (!options_.levelFile.empty()) {
        fileLevel_ = chosenLevel(options_, replay ? &*replay : nullptr);
    }
    int first = options_.level.value_or(0);
    if (replay && !fileLevel_) {
        chosenLevel(options_, &*replay);  // throws if it belongs to another level
        first = options_.level.value_or(replay->levelNumber);
    } else if (first > static_cast<int>(levels_.size())) {
        throw UsageError("there is no level " + std::to_string(first) + ", only 1 to " + std::to_string(levels_.size()));
    } else if (first > 0 && !open(first)) {
        throw UsageError("level " + std::to_string(first) + " is locked: finish level " + std::to_string(first - 1) +
                         " first, or use --practice");
    }

    fullScreen_ = options_.fullScreen || store_.settings().fullScreen;
    scaleForNow_ = options_.scale;
    try {
        openWindow();
        speaker_ = std::make_unique<Speaker>(options_.mute);
    } catch (...) {
        painter_.reset();
        if (context_ != nullptr) SDL_GL_DeleteContext(context_);
        if (window_ != nullptr) SDL_DestroyWindow(window_);
        SDL_Quit();
        throw;
    }
    speaker_->mixer().volumes(store_.settings().music, store_.settings().sounds);
    speaker_->mixer().music(0);

    if (options_.data.empty() && usualDataFolder().empty() && !options_.practice) {
        note("Nothing will be saved: neither XDG_DATA_HOME nor HOME names a folder.", 30);
    }
    collectMessages();
    menu_.chooseLevel(firstUnfinished());
    if (first > 0 || fileLevel_) {
        startLevel(first, !replay, replay);
    }
    catchPointer();
}

Game::~Game() {
    if (controller_ != nullptr) SDL_GameControllerClose(controller_);
    speaker_.reset();
    painter_.reset();
    SDL_GL_DeleteContext(context_);
    SDL_DestroyWindow(window_);
    SDL_Quit();
}

void Game::openWindow() {
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_HIGHDPI_DISABLED, "0");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        throw WindowError(std::string("no display: ") + SDL_GetError());
    }
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);  // the game can do without

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    const int width = std::max(options_.width > 0 ? options_.width : 1280, smallestWidth);
    const int height = std::max(options_.height > 0 ? options_.height : 720, smallestHeight);
    window_ = SDL_CreateWindow("Marble Marcher", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                               SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                   (fullScreen_ ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (window_ == nullptr) {
        throw WindowError(std::string("no window with OpenGL: ") + SDL_GetError());
    }
    SDL_SetWindowMinimumSize(window_, smallestWidth, smallestHeight);
    if (SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<unsigned char*>(iconPixels), iconSize, iconSize, 32,
                                                               iconSize * 4, SDL_PIXELFORMAT_RGBA32)) {
        SDL_SetWindowIcon(window_, icon);
        SDL_FreeSurface(icon);
    }
    makeContext();
}

void Game::makeContext() {
    context_ = SDL_GL_CreateContext(window_);
    if (context_ == nullptr) {
        // Ask what there is instead, for the message.
        const std::string reason = SDL_GetError();
        SDL_GL_ResetAttributes();
        std::string found = "none";
        if (SDL_GLContext old = SDL_GL_CreateContext(window_)) {
            using GetString = decltype(&glGetString);
            const auto getString = reinterpret_cast<GetString>(SDL_GL_GetProcAddress("glGetString"));
            const GLubyte* text = getString != nullptr ? getString(GL_VERSION) : nullptr;
            if (text != nullptr) found = reinterpret_cast<const char*>(text);
            SDL_GL_DeleteContext(old);
        }
        throw WindowError("OpenGL 3.3 is required, but the graphics driver offers: " + found + " (" + reason + ")");
    }
    gl_.load();
    int major = 0, minor = 0;
    gl_.GetIntegerv(GL_MAJOR_VERSION, &major);
    gl_.GetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor < 33) {
        throw WindowError("OpenGL 3.3 is required, but the graphics driver offers: " + openGlVersion(gl_));
    }
    if (SDL_GL_SetSwapInterval(-1) != 0) SDL_GL_SetSwapInterval(1);
    painter_ = std::make_unique<Painter>(gl_);
    sceneCurrent_ = false;
}

void Game::rebuildGraphics() {
    // Nothing of the old context can be used any more, not even for deleting.
    painter_.reset();
    SDL_GL_DeleteContext(context_);
    context_ = nullptr;
    makeContext();
}

int Game::run() {
    Uint64 last = SDL_GetPerformanceCounter();
    const auto frequency = static_cast<double>(SDL_GetPerformanceFrequency());
    for (bool goOn = true; goOn;) {
        const Uint64 now = SDL_GetPerformanceCounter();
        const auto passed = static_cast<std::int64_t>(static_cast<double>(now - last) / frequency * 1e9);
        last = now;
        goOn = frame(passed);
        // Without a display that sets the pace there is no use in more than 250 pictures per second.
        const double busy = static_cast<double>(SDL_GetPerformanceCounter() - now) / frequency;
        if (busy < 0.004) SDL_Delay(static_cast<Uint32>(std::ceil((0.004 - busy) * 1000)));
    }
    if (!options_.record.empty()) {
        if (course_ && !course_->watching()) lastAttempt_ = course_->lastAttempt();
        if (!lastAttempt_ || lastAttempt_->length() == 0) {
            std::cerr << "MarbleMarcher: nothing was played, so '" << options_.record << "' is not written\n";
            return notSaved_ ? 1 : 0;
        }
        const std::string problem = replaceFile(options_.record, lastAttempt_->text());
        if (!problem.empty()) {
            std::cerr << "MarbleMarcher: " << problem << "\n";
            return 1;
        }
    }
    return notSaved_ ? 1 : 0;
}

bool Game::frame(std::int64_t nanoseconds) {
    pictureSeconds_ += (std::min(static_cast<double>(nanoseconds) * 1e-9, 1.0) - pictureSeconds_) * 0.08;
    handleEvents();
    if (quit_ || stopRequested) {
        return false;
    }
    for (int due = clock_.advance(nanoseconds); due > 0; --due) {
        step();
    }
    catchPointer();
    draw();
    SDL_GL_SwapWindow(window_);
    if (gl_.GetGraphicsResetStatus != nullptr && gl_.GetGraphicsResetStatus() != GL_NO_ERROR) {
        rebuildGraphics();
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------- events

void Game::handleEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        handle(event);
    }
}

void Game::handle(const SDL_Event& event) {
    // Positions come in units of the window; the picture may have more points.
    const auto toPoints = [&](int& x, int& y) {
        int w = 0, h = 0;
        SDL_GetWindowSize(window_, &w, &h);
        const SizePair size = drawableSize();
        if (w > 0 && h > 0) {
            x = x * size.width / w;
            y = y * size.height / h;
        }
    };
    switch (event.type) {
        case SDL_QUIT: quit_ = true; break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                held_.releaseAll();
                buttonHeld_ = -1;
                if (playing()) pause();
            }
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) sceneCurrent_ = false;
            break;
        case SDL_KEYDOWN: keyDown(event.key.keysym.scancode, event.key.repeat != 0); break;
        case SDL_KEYUP: held_.release(event.key.keysym.scancode); break;
        case SDL_MOUSEMOTION:
            if (menu_.pointerFree()) {
                int x = event.motion.x, y = event.motion.y;
                toPoints(x, y);
                answer(menu_.pointAt(x, y));
            } else if (pointerCaught_) {
                turn_.move(event.motion.xrel, event.motion.yrel, store_.settings().mouse, store_.settings().inverted);
            }
            break;
        case SDL_MOUSEBUTTONDOWN: {
            int x = event.button.x, y = event.button.y;
            toPoints(x, y);
            mouseDown(event.button.button, x, y);
            break;
        }
        case SDL_MOUSEBUTTONUP: mouseUp(event.button.button); break;
        case SDL_MOUSEWHEEL: wheel(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y); break;
        case SDL_AUDIODEVICEADDED:
        case SDL_AUDIODEVICEREMOVED: speaker_->handle(event.adevice); break;
        case SDL_CONTROLLERDEVICEADDED:
            if (controller_ == nullptr) controller_ = SDL_GameControllerOpen(event.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (controller_ != nullptr &&
                SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller_)) == event.cdevice.which) {
                SDL_GameControllerClose(controller_);
                controller_ = nullptr;
                if (playing()) pause();
            }
            break;
        case SDL_CONTROLLERBUTTONDOWN: controllerButton(event.cbutton.button, true); break;
        default: break;
    }
}

void Game::keyDown(int place, bool repeated) {
    if (menu_.pointerFree()) {
        if (!repeated || place == place::up || place == place::down || place == place::left || place == place::right) {
            answer(menu_.key(place));
        }
        return;
    }
    if (repeated || !course_) {
        return;
    }
    const Bindings& keys = store_.settings().keys;
    held_.press(place);
    const Course::Phase phase = course_->phase();
    if (keys.uses(Action::pause, place) || place == place::escape) {
        pause();
    } else if (phase == Course::Phase::watched) {
        leaveLevel(Page::levels);
    } else if (keys.uses(Action::restart, place)) {
        restartLevel();
    } else if (keys.uses(Action::closer, place)) {
        wheel(1);
    } else if (keys.uses(Action::farther, place)) {
        wheel(-1);
    } else if (place == place::space) {
        skip_ = phase == Course::Phase::flight || phase == Course::Phase::descent;
    } else if (tricksAllowed() && !course_->watching()) {
        if (place >= place::one && place <= place::nine) {
            tricks_.chooseNumber(place - place::one);
        }
        for (const TrickInfo& info : tricks()) {
            if (info.key == place) {
                tricks_.next(info.trick);
                course_->setTricks(tricks_);
            }
        }
    }
}

void Game::mouseDown(int button, int x, int y) {
    if (menu_.pointerFree()) {
        if (menu_.page() == Page::watch) {
            answer(menu_.back());
        } else if (button == SDL_BUTTON_LEFT) {
            answer(menu_.click(x, y));
        }
        return;
    }
    if (!course_) {
        return;
    }
    if (button == SDL_BUTTON_LEFT) {
        buttonHeld_ = 0;
        if (course_->phase() == Course::Phase::watched) leaveLevel(Page::levels);
    } else if (button == SDL_BUTTON_RIGHT) {
        restartLevel();
    } else if (button == SDL_BUTTON_MIDDLE) {
        pause();
    }
}

void Game::mouseUp(int button) {
    if (button != SDL_BUTTON_LEFT) {
        return;
    }
    if (playing() && buttonHeld_ >= 0 && buttonHeld_ <= longestClick) {
        skip_ = course_->phase() == Course::Phase::flight || course_->phase() == Course::Phase::descent;
    }
    buttonHeld_ = -1;
}

void Game::wheel(int clicks) {
    if (!playing() || clicks == 0) {
        return;
    }
    if (tricks_.on(Trick::numbers)) {
        tricks_.turnWheel(clicks);
        course_->setTricks(tricks_);
    } else {
        distance_ = std::clamp(distance_ * std::pow(0.88, std::clamp(clicks, -10, 10)), 5.0, 60.0);
    }
}

// A game controller works like a few keys.
void Game::controllerButton(int button, bool down) {
    if (!down) {
        return;
    }
    if (menu_.pointerFree()) {
        switch (button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: answer(menu_.key(place::up)); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: answer(menu_.key(place::down)); break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: answer(menu_.key(place::left)); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: answer(menu_.key(place::right)); break;
            case SDL_CONTROLLER_BUTTON_A: answer(menu_.key(place::enter)); break;
            case SDL_CONTROLLER_BUTTON_B:
            case SDL_CONTROLLER_BUTTON_START: answer(menu_.back()); break;
            default: break;
        }
    } else if (course_) {
        switch (button) {
            case SDL_CONTROLLER_BUTTON_START: pause(); break;
            case SDL_CONTROLLER_BUTTON_Y:
                restartLevel();
                break;
            case SDL_CONTROLLER_BUTTON_A:
                skip_ = course_->phase() == Course::Phase::flight || course_->phase() == Course::Phase::descent;
                if (course_->phase() == Course::Phase::watched) leaveLevel(Page::levels);
                break;
            default: break;
        }
    }
}

void Game::answer(const Menu::Answer& answer) {
    Mixer& mixer = speaker_->mixer();
    if (answer.focusMoved) {
        mixer.play(Sound::hover);
    }
    if (answer.command == Command::none) {
        return;
    }
    mixer.play(Sound::click);
    Settings settings = store_.settings();
    const auto item = static_cast<SettingItem>(answer.argument);
    switch (answer.command) {
        case Command::play:
            completeRun_ = true;
            runSteps_ = 0;
            startLevel(answer.argument, true);
            break;
        case Command::startLevel:
            completeRun_ = false;
            startLevel(answer.argument, true);
            break;
        case Command::watchRun: {
            const Level& level = levels_[static_cast<std::size_t>(answer.argument - 1)];
            if (std::optional<Replay> run = store_.bestRun(answer.argument, level)) {
                completeRun_ = false;
                startLevel(answer.argument, false, run);
            }
            break;
        }
        case Command::resume: resume(); break;
        case Command::restart:
            restartLevel();
            resume();
            break;
        case Command::leaveLevel: leaveLevel(Page::title); break;
        case Command::goOn: startLevel(course_ ? course_->number() + 1 : 1, true); break;
        case Command::quit: quit_ = true; break;
        case Command::changeSetting:
            stepSetting(settings, item, answer.part < 0 ? -1 : 1);
            useSettings(settings);
            break;
        case Command::placeSetting:
            placeSetting(settings, item, answer.part);
            useSettings(settings);
            break;
        case Command::bindKey:
            settings.keys.bind(static_cast<Action>(answer.argument), static_cast<int>(answer.part));
            useSettings(settings);
            break;
        case Command::usualKeys:
            settings.keys = Bindings();
            useSettings(settings);
            break;
        case Command::none:
        case Command::open:
        case Command::back:
        case Command::turnPage:
        case Command::chooseKey: break;
    }
}

void Game::useSettings(const Settings& settings) {
    const Settings before = store_.settings();
    store_.setSettings(settings);
    speaker_->mixer().volumes(settings.music, settings.sounds);
    if (settings.fullScreen != before.fullScreen) setFullScreen(settings.fullScreen);
    if (settings.picture != before.picture) scaleForNow_.reset();
    collectMessages();
}

void Game::setFullScreen(bool on) {
    if (SDL_SetWindowFullscreen(window_, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) == 0) {
        fullScreen_ = on;
    } else {
        note(std::string("Full screen is not possible: ") + SDL_GetError());
    }
}

// ---------------------------------------------------------------------------------------------------- course

void Game::startLevel(int number, bool flight, std::optional<Replay> replay) {
    const Level& level = fileLevel_ ? *fileLevel_ : levels_[static_cast<std::size_t>(number - 1)];
    Course::Start start;
    start.flight = flight && !store_.settings().calm;
    start.replay = std::move(replay);
    if (course_ && !course_->watching() && course_->lastAttempt().length() > 0) {
        lastAttempt_ = course_->lastAttempt();
    }
    course_.emplace(level, number, std::move(start));
    turn_.start(course_->firstHeading());
    tricks_.reset();
    record_.reset();
    held_.releaseAll();
    skip_ = false;
    buttonHeld_ = -1;
    levelSteps_ = 0;
    menu_.replace(Page::none);
    if (number > 0) menu_.chooseLevel(number);
    speaker_->mixer().music((std::max(number, 1) - 1) / levelsPerTune % tuneCount);
    speaker_->mixer().quietMusic(false);
}

void Game::restartLevel() {
    course_->restart();
    record_.reset();
    turn_.start(course_->firstHeading(), turn_.pitch());
}

void Game::nextLevel() {
    if (!completeRun_) {
        restartLevel();
        return;
    }
    const int number = course_->number();
    const int count = static_cast<int>(levels_.size());
    if (number >= count) {
        menu_.replace(Page::finale);
    } else if (number == count / 2) {
        menu_.replace(Page::interlude);
    } else {
        startLevel(number + 1, true);
    }
}

void Game::leaveLevel(Page page) {
    if (course_ && !course_->watching() && course_->lastAttempt().length() > 0) {
        lastAttempt_ = course_->lastAttempt();
    }
    course_.reset();
    fileLevel_.reset();
    completeRun_ = false;
    menu_.replace(Page::title);
    if (page != Page::title) menu_.open(page);
    speaker_->mixer().music(0);
    speaker_->mixer().quietMusic(false);
}

void Game::pause() {
    held_.releaseAll();
    buttonHeld_ = -1;
    pausedSteps_ = 0;
    menu_.replace(Page::pause);
    speaker_->mixer().quietMusic(true);
}

void Game::resume() {
    menu_.replace(Page::none);
    if (course_ && pausedSteps_ > 2 * stepsPerSecond) {
        course_->resumeAfterPause();
    }
    speaker_->mixer().quietMusic(false);
}

// The pointer is caught exactly while no menu is open. The way it is put back must not turn the camera.
void Game::catchPointer() {
    const bool wanted = !menu_.pointerFree();
    if (wanted != pointerCaught_) {
        SDL_SetRelativeMouseMode(wanted ? SDL_TRUE : SDL_FALSE);
        SDL_GetRelativeMouseState(nullptr, nullptr);
        SDL_FlushEvent(SDL_MOUSEMOTION);
        pointerCaught_ = wanted;
    }
}

Course::Looking Game::looking() const { return {turn_.headingTurns(), turn_.pitch(), distance_}; }

void Game::step() {
    ++steps_;
    for (Note& note : notes_) --note.steps;
    std::erase_if(notes_, [](const Note& note) { return note.steps <= 0; });
    if (!playing()) {
        ++pausedSteps_;
        return;
    }
    ++levelSteps_;
    if (buttonHeld_ >= 0) ++buttonHeld_;

    Course::Input input;
    input.keys = held_.steering(store_.settings().keys);
    if (controller_ != nullptr) {
        const auto axis = [&](SDL_GameControllerAxis which) { return SDL_GameControllerGetAxis(controller_, which) / 32768.0; };
        const auto button = [&](SDL_GameControllerButton which) { return SDL_GameControllerGetButton(controller_, which) != 0; };
        int keys = input.keys;
        const double x = axis(SDL_CONTROLLER_AXIS_LEFTX), y = axis(SDL_CONTROLLER_AXIS_LEFTY);
        if (x < -0.35 || button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) keys |= Steering::left;
        if (x > 0.35 || button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) keys |= Steering::right;
        if (y < -0.35 || button(SDL_CONTROLLER_BUTTON_DPAD_UP)) keys |= Steering::ahead;
        if (y > 0.35 || button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) keys |= Steering::back;
        input.keys = static_cast<std::uint8_t>(keys);
        const auto counts = [](double v) { return std::abs(v) < 0.15 ? 0 : static_cast<int>(std::lround(v * 9)); };
        turn_.move(counts(axis(SDL_CONTROLLER_AXIS_RIGHTX)), counts(axis(SDL_CONTROLLER_AXIS_RIGHTY)), store_.settings().mouse,
                   store_.settings().inverted);
    }
    input.heading = turn_.heading();
    input.hurry = buttonHeld_ > longestClick;
    input.skip = std::exchange(skip_, false);
    input.looking = looking();
    obeyNews(course_->step(input));
}

void Game::obeyNews(const Course::News& news) {
    Mixer& mixer = speaker_->mixer();
    if (news.count > 0) mixer.play(Sound::count);
    if (news.go) mixer.play(Sound::go);
    if (news.hit > 0) mixer.bounce(news.hit, course_->clock());
    if (news.fallen) mixer.play(Sound::fall);
    if (news.crushed) mixer.play(Sound::crushed);
    if ((news.fallen || news.crushed) && !course_->watching()) {
        turn_.start(course_->firstHeading(), turn_.pitch());
    }
    if (news.reached) {
        mixer.play(Sound::goal);
        const int number = course_->number();
        if (course_->counts() && number > 0) {
            const bool wasOpen = number >= static_cast<int>(levels_.size()) || open(number + 1);
            record_ = store_.finished(number, course_->level(), course_->clock(), course_->lastAttempt());
            if (!wasOpen && open(number + 1)) mixer.play(Sound::unlock);
            collectMessages();
        }
        runSteps_ += course_->clock();
    }
    if (news.over) {
        if (course_->watching()) {
            if (course_->phase() == Course::Phase::won) leaveLevel(options_.replay.empty() ? Page::levels : Page::title);
        } else {
            nextLevel();
        }
    }
}

// ---------------------------------------------------------------------------------------------------- pictures

Game::SizePair Game::drawableSize() const {
    SizePair size{0, 0};
    SDL_GL_GetDrawableSize(window_, &size.width, &size.height);
    return {std::max(size.width, 1), std::max(size.height, 1)};
}

int Game::scenePercent() const {
    if (scaleForNow_) return *scaleForNow_;
    return store_.settings().picture > 0 ? store_.settings().picture : resolution_.percent();
}

Scene Game::backgroundScene(double part, int width, int height) const {
    // Behind the menu: the last level that is open; on its own page one open level after the other.
    std::vector<int> shown;
    for (int number = 1; number <= static_cast<int>(levels_.size()); ++number) {
        if (open(number)) shown.push_back(number);
    }
    const std::int64_t round = steps_ / stepsPerRound;
    const std::size_t index = menu_.page() == Page::watch ? static_cast<std::size_t>(round) % shown.size() : shown.size() - 1;
    const Level& level = levels_[static_cast<std::size_t>(shown[index] - 1)];
    const bool calm = store_.settings().calm;
    const double time = calm ? 0 : static_cast<double>(steps_) + part;
    Scene scene = sceneOf(level, level.shape.at(time));
    scene.marbleShown = 0;
    scene.flagShown = 0;
    aim(scene, flightView(level, time / stepsPerRound), width, height);
    return scene;
}

MenuFacts Game::menuFacts() const {
    MenuFacts facts;
    facts.levels = &levels_;
    facts.store = &store_;
    facts.settings = &store_.settings();
    facts.practice = options_.practice;
    facts.automaticPercent = resolution_.percent();
    facts.runSteps = runSteps_;
    facts.nextLevel = firstUnfinished();
    facts.keyName = keyName;
    for (const Note& note : notes_) facts.messages.push_back(note.text);
    return facts;
}

int Game::firstUnfinished() const {
    for (int number = 1; number <= static_cast<int>(levels_.size()); ++number) {
        if (!store_.best(number, levels_[static_cast<std::size_t>(number - 1)])) return number;
    }
    return 1;
}

void Game::draw() {
    const SizePair window = drawableSize();
    const double percent = scenePercent() / 100.0;
    const SizePair size{std::max(static_cast<int>(window.width * percent), 16), std::max(static_cast<int>(window.height * percent), 16)};
    const double part = clock_.part();

    const bool frozen = course_ && !playing();
    const bool sameSize = size.width == sceneSize_.width && size.height == sceneSize_.height;
    std::optional<Scene> scene;
    if (!frozen || !sceneCurrent_ || !sameSize) {
        scene = course_ ? course_->picture(frozen ? 1.0 : part, looking(), size.width, size.height)
                        : backgroundScene(part, size.width, size.height);
        painter_->drawScene(*scene, size.width, size.height);
        sceneSize_ = size;
        sceneCurrent_ = frozen;
    }

    overlay_.clear();
    if (playing()) {
        DisplayFacts facts;
        facts.course = &*course_;
        facts.scene = &*scene;
        if (completeRun_) {
            const bool added = course_->phase() == Course::Phase::won;  // the present time is already in the sum
            facts.runSteps = runSteps_ - (added ? course_->clock() : 0);
        }
        if (store_.settings().frameRate) facts.pictures = 1.0 / std::max(pictureSeconds_, 1e-4);
        facts.record = record_;
        facts.level = course_->number();
        facts.stepsShown = levelSteps_;
        facts.tricks = &tricks_;
        for (const Note& note : notes_) facts.messages.push_back(note.text);
        drawDisplay(overlay_, window.width, window.height, facts);
    } else {
        menu_.arrange(window.width, window.height, menuFacts());
        menu_.draw(overlay_);
    }
    painter_->show(window.width, window.height, overlay_);

    const double seconds = painter_->takeSceneSeconds();
    if (seconds > 0 && !scaleForNow_ && store_.settings().picture == 0) {
        resolution_.measured(seconds);
    }
}

void Game::note(const std::string& text, int seconds) { notes_.push_back({text, seconds * stepsPerSecond}); }

void Game::collectMessages() {
    for (const std::string& message : store_.takeMessages()) {
        note(message, 20);
        std::cerr << "MarbleMarcher: " << message << "\n";
        // Something the player expects to be kept is lost: the program also says so with its exit status.
        if (message.starts_with("Not saved") || message.starts_with("The run is not kept")) notSaved_ = true;
    }
}

std::string Game::keyName(int place) {
    const auto code = static_cast<SDL_Scancode>(place);
    std::string name = SDL_GetKeyName(SDL_GetKeyFromScancode(code));  // what is printed on the present keyboard
    if (name.empty() || !canShow(name)) name = SDL_GetScancodeName(code);
    return name.empty() ? "key " + std::to_string(place) : name;
}

}  // namespace marble
