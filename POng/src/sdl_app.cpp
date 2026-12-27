#include "sdl_app.h"

#include "window.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <thread>

#include <fcntl.h>
#include <unistd.h>

namespace pong {
namespace {

constexpr int kFirstWidth = 960;
constexpr int kFirstHeight = 720;
constexpr double kShortestPicture = 1.0 / 240; // seconds
constexpr Uint32 kHeldAtReturn = 100;          // milliseconds

double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Libraries for display and sound write reports of their own to standard error if there is no device. One line of our
// own is enough.
class QuietErrors {
public:
    QuietErrors() : saved_(fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3)) {
        const int nowhere = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (saved_ >= 0 && nowhere >= 0) {
            dup2(nowhere, STDERR_FILENO);
        }
        if (nowhere >= 0) {
            close(nowhere);
        }
    }
    ~QuietErrors() {
        if (saved_ >= 0) {
            dup2(saved_, STDERR_FILENO);
            close(saved_);
        }
    }
    QuietErrors(const QuietErrors&) = delete;
    QuietErrors& operator=(const QuietErrors&) = delete;

private:
    int saved_;
};

// The keys are found by their letters. A keyboard without Latin letters is used by the places of the keys.
std::optional<Key> keyFor(const SDL_Keysym& key) {
    switch (key.sym) {
    case SDLK_SPACE:
        return Key::Go;
    case SDLK_F11:
        return Key::FullScreen;
    case SDLK_ESCAPE:
        return Key::Quit;
    case SDLK_UP:
        return Key::RightUp;
    case SDLK_DOWN:
        return Key::RightDown;
    case SDLK_p:
        return Key::Pause;
    case SDLK_m:
        return Key::Sound;
    case SDLK_w:
        return Key::LeftUp;
    case SDLK_s:
        return Key::LeftDown;
    default:
        break;
    }
    if (key.sym < 128 || (key.sym & SDLK_SCANCODE_MASK) != 0) {
        return std::nullopt;
    }
    switch (key.scancode) {
    case SDL_SCANCODE_P:
        return Key::Pause;
    case SDL_SCANCODE_M:
        return Key::Sound;
    case SDL_SCANCODE_W:
        return Key::LeftUp;
    case SDL_SCANCODE_S:
        return Key::LeftDown;
    default:
        return std::nullopt;
    }
}

bool movesPaddle(Key key) {
    return key == Key::RightUp || key == Key::RightDown || key == Key::LeftUp || key == Key::LeftDown;
}

bool isCross(int button) {
    return button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
           button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
}

std::string nameOfController(int number) {
    const char* name = SDL_JoystickNameForIndex(number);
    std::string text = name != nullptr ? name : "controller without a name";
    std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < ' ' || c == 127; }, '?');
    return text;
}

// Returns why there is no display, or an empty text.
std::string openDisplay() {
    {
        const QuietErrors quiet;
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            return SDL_GetError();
        }
    }
    // Without a display SDL is content with a driver that shows nothing, and the game would run on invisibly. That is
    // only right if somebody has asked for it, as the tests do.
    const char* current = SDL_GetCurrentVideoDriver();
    const std::string driver = current != nullptr ? current : "";
    const char* wanted = SDL_getenv("SDL_VIDEODRIVER");
    if (driver != "offscreen" && driver != "dummy" && driver != "evdev") {
        return "";
    }
    if (wanted != nullptr && std::string(wanted).find(driver) != std::string::npos) {
        return "";
    }
    const char* display = SDL_getenv("DISPLAY");
    return display == nullptr || *display == '\0' ? "DISPLAY is not set"
                                                  : "\"" + printable(display) + "\" cannot be opened";
}

volatile std::sig_atomic_t stopSignal = 0;

} // namespace

SdlApp::SdlApp(const Options& options) : options_(options), game_(options.game) {}

SdlApp::~SdlApp() {
    closeSound();
    stick_.reset();
    pad_.reset();
    renderer_.reset();
    window_.reset();
    SDL_Quit();
}

std::string SdlApp::open() {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // playInWindow() has its own
    if (options_.game.control == Control::Joystick) {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
            return std::string("controllers cannot be used: ") + SDL_GetError();
        }
        const int count = SDL_NumJoysticks();
        if (count <= 0) {
            return "no controller found";
        }
        if (options_.controller >= count) {
            return "there is no controller " + std::to_string(options_.controller) + ", the last one is " +
                   std::to_string(count - 1) + " (see pong --list-joysticks)";
        }
        if (!openController(options_.controller)) {
            return "controller " + std::to_string(options_.controller) + " cannot be used: " + SDL_GetError();
        }
    }

    if (const std::string problem = openDisplay(); !problem.empty()) {
        return "no display: " + problem;
    }
    isFullScreen_ = game_.isFullScreen();
    const Uint32 mode = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                        (isFullScreen_ ? static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0U);
    window_.reset(SDL_CreateWindow("POng", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kFirstWidth, kFirstHeight,
                                   mode));
    if (!window_) {
        return std::string("no window: ") + SDL_GetError();
    }
    SDL_SetWindowMinimumSize(window_.get(), 320, 240); // a dot of the smallest letters is one pixel
    for (const Uint32 kind : {static_cast<Uint32>(SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC),
                              static_cast<Uint32>(SDL_RENDERER_ACCELERATED),
                              static_cast<Uint32>(SDL_RENDERER_SOFTWARE)}) {
        renderer_.reset(SDL_CreateRenderer(window_.get(), -1, kind));
        if (renderer_) {
            break;
        }
    }
    if (!renderer_) {
        return std::string("nothing can be drawn: ") + SDL_GetError();
    }
    followGame();
    return "";
}

bool SdlApp::openController(int number) {
    SDL_Joystick* joystick = nullptr;
    if (SDL_IsGameController(number) == SDL_TRUE) {
        pad_.reset(SDL_GameControllerOpen(number));
        joystick = pad_ ? SDL_GameControllerGetJoystick(pad_.get()) : nullptr;
    }
    if (joystick == nullptr) {
        stick_.reset(SDL_JoystickOpen(number));
        joystick = stick_.get();
    }
    controllerId_ = joystick != nullptr ? SDL_JoystickInstanceID(joystick) : -1;
    return joystick != nullptr;
}

void SdlApp::openSound() {
    hasTriedSound_ = true;
    std::string problem;
    {
        const QuietErrors quiet;
        SDL_AudioSpec wanted{};
        wanted.freq = kSampleRate;
        wanted.format = AUDIO_S16SYS;
        wanted.channels = 1;
        wanted.samples = 512; // about a hundredth of a second between the contact and its sound
        wanted.userdata = &mixer_;
        wanted.callback = [](void* mixer, Uint8* bytes, int size) {
            static_cast<Mixer*>(mixer)->mix(reinterpret_cast<std::int16_t*>(bytes),
                                            static_cast<std::size_t>(size) / sizeof(std::int16_t));
        };
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            sound_ = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);
        }
        if (sound_ == 0) {
            problem = SDL_GetError();
        }
    }
    if (sound_ == 0) {
        std::cerr << "pong: no sound: " << printable(problem) << '\n';
        return;
    }
    SDL_PauseAudioDevice(sound_, 0);
}

void SdlApp::closeSound() {
    if (sound_ != 0) {
        SDL_CloseAudioDevice(sound_);
        sound_ = 0;
    }
}

void SdlApp::handleEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
        handle(event);
    }
    readController();
    followGame();
}

void SdlApp::handle(const SDL_Event& event) {
    switch (event.type) {
    case SDL_QUIT:
        game_.press(Key::Quit);
        break;
    case SDL_KEYDOWN:
        // SDL forgets all keys when the focus goes. If a key is still held when it returns, the next repetition of the
        // system looks like a new press.
        if (const auto key = keyFor(event.key.keysym);
            key && event.key.repeat == 0 &&
            (movesPaddle(*key) || !focusReturned_ || event.key.timestamp - *focusReturned_ >= kHeldAtReturn)) {
            game_.press(*key);
        }
        break;
    case SDL_KEYUP:
        if (const auto key = keyFor(event.key.keysym)) {
            game_.release(*key);
        }
        break;
    case SDL_MOUSEMOTION:
        // The first message only says where the pointer already was.
        if (event.motion.xrel != 0 || event.motion.yrel != 0) {
            int windowHeight = 0;
            int pixelHeight = 0;
            SDL_GetWindowSize(window_.get(), nullptr, &windowHeight);
            SDL_GetRendererOutputSize(renderer_.get(), nullptr, &pixelHeight);
            const double scale = windowHeight > 0 ? static_cast<double>(pixelHeight) / windowHeight : 1;
            game_.pointAt(toFieldHeight(field_, event.motion.y * scale));
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        if (pad_ && event.cbutton.which == controllerId_ && !isCross(event.cbutton.button)) {
            game_.pressButton();
        }
        break;
    case SDL_JOYBUTTONDOWN:
        if (stick_ && event.jbutton.which == controllerId_) {
            game_.pressButton();
        }
        break;
    case SDL_JOYDEVICEREMOVED:
        if (controllerId_ >= 0 && event.jdevice.which == controllerId_) {
            pad_.reset();
            stick_.reset();
            controllerId_ = -1;
            game_.controllerLost();
        }
        break;
    case SDL_JOYDEVICEADDED:
        if (options_.game.control == Control::Joystick && controllerId_ < 0 && openController(event.jdevice.which)) {
            game_.controllerBack();
        }
        break;
    case SDL_AUDIODEVICEREMOVED:
        if (event.adevice.iscapture == 0 && sound_ != 0 && event.adevice.which == sound_) {
            closeSound();
            std::cerr << "pong: the sound device is gone\n";
        }
        break;
    case SDL_WINDOWEVENT:
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST || event.window.event == SDL_WINDOWEVENT_MINIMIZED) {
            game_.focusLost();
            hasLostFocus_ = true;
        } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED && hasLostFocus_) {
            focusReturned_ = event.window.timestamp;
        }
        mustDraw_ = true;
        break;
    case SDL_RENDER_TARGETS_RESET:
    case SDL_RENDER_DEVICE_RESET:
        mustDraw_ = true;
        break;
    default:
        break;
    }
}

void SdlApp::readController() {
    constexpr double kFull = 32767;
    if (pad_) {
        const auto isDown = [&](SDL_GameControllerButton button) {
            return static_cast<int>(SDL_GameControllerGetButton(pad_.get(), button));
        };
        game_.moveStick(SDL_GameControllerGetAxis(pad_.get(), SDL_CONTROLLER_AXIS_LEFTY) / kFull,
                        isDown(SDL_CONTROLLER_BUTTON_DPAD_DOWN) - isDown(SDL_CONTROLLER_BUTTON_DPAD_UP));
    } else if (stick_) {
        const Uint8 hat = SDL_JoystickNumHats(stick_.get()) > 0 ? SDL_JoystickGetHat(stick_.get(), 0) : 0;
        const double axis = SDL_JoystickNumAxes(stick_.get()) > 1 ? SDL_JoystickGetAxis(stick_.get(), 1) / kFull : 0;
        game_.moveStick(axis, ((hat & SDL_HAT_DOWN) != 0 ? 1 : 0) - ((hat & SDL_HAT_UP) != 0 ? 1 : 0));
    }
}

void SdlApp::followGame() {
    if (game_.isFullScreen() != isFullScreen_) {
        const bool wanted = game_.isFullScreen();
        if (SDL_SetWindowFullscreen(window_.get(), wanted ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) == 0) {
            isFullScreen_ = wanted;
        } else {
            std::cerr << "pong: the full screen cannot be changed: " << SDL_GetError() << '\n';
            game_.setFullScreen(isFullScreen_);
        }
        mustDraw_ = true;
    }
    if (game_.isMoving() != isPointerHidden_) {
        isPointerHidden_ = game_.isMoving();
        SDL_ShowCursor(isPointerHidden_ ? SDL_DISABLE : SDL_ENABLE);
    }
    if (game_.hasSound() && !hasTriedSound_) {
        openSound();
    }
}

void SdlApp::advance(double seconds) {
    Match::Events events;
    for (long steps = clock_.stepsFor(seconds); steps > 0; --steps) {
        const Match::Events now = game_.step();
        events.paddle = events.paddle || now.paddle;
        events.wall = events.wall || now.wall;
        events.point = events.point || now.point;
    }
    if (sound_ != 0 && game_.hasSound() && (events.paddle || events.wall || events.point)) {
        SDL_LockAudioDevice(sound_);
        if (events.paddle) {
            mixer_.start(Tone::Paddle);
        }
        if (events.wall) {
            mixer_.start(Tone::Wall);
        }
        if (events.point) {
            mixer_.start(Tone::Point);
        }
        SDL_UnlockAudioDevice(sound_);
    }
}

bool SdlApp::draw() {
    int width = 0;
    int height = 0;
    if (SDL_GetRendererOutputSize(renderer_.get(), &width, &height) != 0) {
        error_ = SDL_GetError();
        return false;
    }
    const PixelBox field = fitField(width, height);
    std::vector<Box> picture;
    for (const Shape& shape : compose(game_).shapes) {
        const Box box{shape.shade, toPixels(field, shape)};
        if (box.place.width > 0 && box.place.height > 0) {
            picture.push_back(box);
        }
    }
    if (!mustDraw_ && field == field_ && picture == picture_) {
        return false;
    }
    mustDraw_ = false;
    field_ = field;
    picture_ = std::move(picture);

    const auto useShade = [&](Shade shade) {
        const Uint8 value = shade == Shade::White ? 255 : shade == Shade::Grey ? 150 : 0;
        return SDL_SetRenderDrawColor(renderer_.get(), value, value, value, 255) == 0;
    };
    bool isFine = useShade(Shade::Black) && SDL_RenderClear(renderer_.get()) == 0;
    for (const Box& box : picture_) {
        const SDL_Rect place{box.place.x, box.place.y, box.place.width, box.place.height};
        isFine = isFine && useShade(box.shade) && SDL_RenderFillRect(renderer_.get(), &place) == 0;
    }
    if (!isFine) {
        error_ = SDL_GetError();
        return false;
    }
    SDL_RenderPresent(renderer_.get());
    return true;
}

void SdlApp::waitForNextPicture(bool hasDrawn) {
    if (!game_.isMoving()) {
        SDL_WaitEventTimeout(nullptr, 100);
        return;
    }
    if (!hasDrawn) {
        SDL_WaitEventTimeout(nullptr, 10); // nobody moves a paddle, and the ball has not been served
        return;
    }
    // The display usually sets the pace. This is for displays that do not.
    const double now = secondsNow();
    if (nextPicture_ > now) {
        std::this_thread::sleep_for(std::chrono::duration<double>(nextPicture_ - now));
    }
    nextPicture_ = std::max(nextPicture_, now) + kShortestPicture;
}

int SdlApp::run(const volatile std::sig_atomic_t& stop) {
    double last = secondsNow();
    while (!game_.wantsToQuit() && stop == 0) {
        const bool wasMoving = game_.isMoving();
        handleEvents();
        const double now = secondsNow();
        if (wasMoving) {
            advance(std::min(now - last, kLongestDelay));
        }
        last = now;
        const bool hasDrawn = draw();
        if (!error_.empty()) {
            std::cerr << "pong: nothing can be drawn: " << error_ << '\n';
            return 1;
        }
        waitForNextPicture(hasDrawn);
    }
    return 0;
}

int playInWindow(const Options& options) {
    struct sigaction action {};
    action.sa_handler = [](int) { stopSignal = 1; };
    action.sa_flags = static_cast<int>(SA_RESETHAND); // a second signal ends a program that hangs
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);

    SdlApp app(options);
    if (const std::string problem = app.open(); !problem.empty()) {
        std::cerr << "pong: " << problem << '\n';
        return 1;
    }
    return app.run(stopSignal);
}

int listControllers() {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_JOYSTICK) != 0) {
        std::cerr << "pong: controllers cannot be used: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) {
        std::cout << i << ": " << nameOfController(i) << '\n';
    }
    if (count <= 0) {
        std::cout << "No controller found\n";
    }
    SDL_Quit();
    return 0;
}

} // namespace pong
