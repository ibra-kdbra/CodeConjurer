#include "window.h"

#include <SFML/Audio.hpp>
#include <SFML/Graphics.hpp>
#include <SFML/Window.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <sstream>

#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace hangman {
namespace {

// Sound libraries write long reports to standard error if there is no device. One line of our own is enough.
class QuietErrors {
public:
    QuietErrors() : library_(sf::err().rdbuf(text_.rdbuf())), saved_(dup(STDERR_FILENO)) {
        std::cerr.flush();
        const int nowhere = open("/dev/null", O_WRONLY | O_CLOEXEC);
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
        sf::err().rdbuf(library_);
    }
    QuietErrors(const QuietErrors&) = delete;
    QuietErrors& operator=(const QuietErrors&) = delete;
    std::string text() const { return text_.str(); }

private:
    std::ostringstream text_;
    std::streambuf* library_;
    int saved_;
};

class Loudspeaker {
public:
    // Null if there is no sound device.
    static std::unique_ptr<Loudspeaker> open() {
        const QuietErrors quiet;
        auto speaker = std::unique_ptr<Loudspeaker>(new Loudspeaker);
        // SFML 2 does not return this failure, it only writes about it.
        if (!quiet.text().empty()) {
            speaker.reset();
        }
        return speaker;
    }

    void play(Sound sound) {
        playing_.remove_if([](const sf::Sound& old) { return old.getStatus() == sf::Sound::Stopped; });
        playing_.emplace_back(buffers_.at(sound));
        playing_.back().play();
    }

private:
    Loudspeaker() {
        for (Sound sound : kAllSounds) {
            const std::vector<std::int16_t> samples = soundSamples(sound);
            buffers_[sound].loadFromSamples(samples.data(), samples.size(), 1, kSampleRate);
        }
    }

    std::map<Sound, sf::SoundBuffer> buffers_;
    std::list<sf::Sound> playing_;
};

std::optional<Key> keyFrom(sf::Keyboard::Key key) {
    switch (key) {
    case sf::Keyboard::Enter:
        return Key::Enter;
    case sf::Keyboard::Space:
        return Key::Space;
    case sf::Keyboard::Tab:
        return Key::Tab;
    case sf::Keyboard::Escape:
        return Key::Escape;
    case sf::Keyboard::Backspace:
        return Key::Backspace;
    case sf::Keyboard::F1:
        return Key::F1;
    case sf::Keyboard::F2:
        return Key::F2;
    case sf::Keyboard::F3:
        return Key::F3;
    case sf::Keyboard::F4:
        return Key::F4;
    case sf::Keyboard::F11:
        return Key::F11;
    default:
        return std::nullopt;
    }
}

class Window {
public:
    explicit Window(GameScreen& screen) : screen_(screen) {
        openWindow();
        if (screen_.soundOn()) {
            openLoudspeaker();
        }
    }

    bool isOpen() const { return window_.isOpen(); }

    void run() {
        using Clock = std::chrono::steady_clock;
        auto last = Clock::now();
        while (window_.isOpen() && !screen_.isFinished()) {
            bool sawEvent = false;
            for (sf::Event event; window_.pollEvent(event); sawEvent = true) {
                handle(event);
            }
            const auto now = Clock::now();
            screen_.passTime(std::chrono::duration<double>(now - last).count());
            last = now;
            followFullScreen();
            for (Sound sound : screen_.takeSounds()) {
                openLoudspeaker(); // a game that began without sound opens it when it is first needed
                if (speaker_ != nullptr) {
                    speaker_->play(sound);
                }
            }
            if (window_.isOpen() && screen_.needsDrawing()) {
                show();
            } else if (!sawEvent) {
                // Nothing moves by itself in this game. Sixty looks per second feel immediate and cost next to nothing.
                sf::sleep(sf::milliseconds(16));
            }
        }
        window_.close();
    }

private:
    void openLoudspeaker() {
        if (triedSound_) {
            return;
        }
        triedSound_ = true;
        speaker_ = Loudspeaker::open();
        if (speaker_ == nullptr) {
            std::cerr << "hangman: no sound device, playing without sound\n";
        }
    }

    void openWindow() {
        // SFML also writes about harmless things here, such as missing vertical synchronisation.
        std::ostringstream report;
        std::streambuf* const usual = sf::err().rdbuf(report.rdbuf());
        if (isFullScreen_) {
            window_.create(sf::VideoMode::getDesktopMode(), "Hangman", sf::Style::Fullscreen);
        } else {
            window_.create(sf::VideoMode(1080, 820), "Hangman", sf::Style::Default);
        }
        sf::err().rdbuf(usual);
        if (!window_.isOpen()) {
            std::cerr << report.str();
        }
        window_.setKeyRepeatEnabled(false);
        pixels_ = std::make_unique<sf::Texture>();
        screen_.requestDrawing();
    }

    void handle(const sf::Event& event) {
        switch (event.type) {
        case sf::Event::Closed:
            window_.close();
            break;
        case sf::Event::Resized:
        case sf::Event::GainedFocus:
            screen_.requestDrawing();
            break;
        case sf::Event::LostFocus:
            screen_.focusLost();
            break;
        case sf::Event::KeyPressed:
            if (const auto key = keyFrom(event.key.code)) {
                screen_.keyDown(*key);
            }
            break;
        case sf::Event::KeyReleased:
            if (const auto key = keyFrom(event.key.code)) {
                screen_.keyUp(*key);
            }
            break;
        case sf::Event::TextEntered:
            screen_.typed(event.text.unicode);
            break;
        case sf::Event::MouseButtonPressed:
            if (event.mouseButton.button == sf::Mouse::Left) {
                screen_.click(onCanvas(event.mouseButton.x, event.mouseButton.y));
            }
            break;
        default:
            break;
        }
    }

    // Switching makes a new window. The release of F11 can get lost with the old one, so the keyboard is asked.
    void followFullScreen() {
        if (screen_.takeFullScreenRequest()) {
            isFullScreen_ = !isFullScreen_;
            openWindow();
            waitsForRelease_ = true;
        }
        if (waitsForRelease_ && !sf::Keyboard::isKeyPressed(sf::Keyboard::F11)) {
            screen_.keyUp(Key::F11);
            waitsForRelease_ = false;
        }
    }

    sf::Vector2i canvasSize() const {
        const sf::Vector2u size = window_.getSize();
        const auto [width, height] = pictureSize(static_cast<int>(size.x), static_cast<int>(size.y));
        return {width, height};
    }

    Point onCanvas(int x, int y) const {
        const sf::Vector2u size = window_.getSize();
        const sf::Vector2i canvas = canvasSize();
        return {static_cast<float>(x) * static_cast<float>(canvas.x) / static_cast<float>(std::max(size.x, 1u)),
                static_cast<float>(y) * static_cast<float>(canvas.y) / static_cast<float>(std::max(size.y, 1u))};
    }

    void show() {
        const sf::Vector2i size = canvasSize();
        Canvas canvas(size.x, size.y);
        screen_.draw(canvas);
        const sf::Vector2u wanted(static_cast<unsigned>(size.x), static_cast<unsigned>(size.y));
        if (pixels_->getSize() != wanted) {
            pixels_->create(wanted.x, wanted.y);
            pixels_->setSmooth(true);
        }
        pixels_->update(canvas.pixels().data());
        window_.setView(sf::View(sf::FloatRect(0, 0, static_cast<float>(size.x), static_cast<float>(size.y))));
        window_.clear(sf::Color::White);
        window_.draw(sf::Sprite(*pixels_));
        window_.display();
    }

    GameScreen& screen_;
    sf::RenderWindow window_;
    std::unique_ptr<sf::Texture> pixels_;
    std::unique_ptr<Loudspeaker> speaker_;
    bool triedSound_ = false;
    bool isFullScreen_ = false;
    bool waitsForRelease_ = false;
};

} // namespace

std::string displayProblem() {
#if defined(__linux__) || defined(__FreeBSD__)
    // SFML 2 aborts the program if it finds no X server, and it crashes if the server has no OpenGL. So the server
    // is asked first, with the X11 library that SFML has loaded anyway.
    using OpenDisplay = void* (*)(const char*);
    using QueryExtension = int (*)(void*, const char*, int*, int*, int*);
    const auto openDisplay = reinterpret_cast<OpenDisplay>(dlsym(RTLD_DEFAULT, "XOpenDisplay"));
    const auto queryExtension = reinterpret_cast<QueryExtension>(dlsym(RTLD_DEFAULT, "XQueryExtension"));
    if (openDisplay == nullptr || queryExtension == nullptr) {
        return {};
    }
    // This connection stays open until the program ends. Some servers start anew when their last client leaves, and
    // would refuse the connection that SFML makes a moment later.
    static void* const display = openDisplay(nullptr);
    if (display == nullptr) {
        const char* name = std::getenv("DISPLAY");
        return name == nullptr || *name == '\0' ? "no display: DISPLAY is not set"
                                                : "no display: cannot connect to \"" + printable(name) + "\"";
    }
    int opcode = 0;
    int event = 0;
    int error = 0;
    const bool hasOpenGl = queryExtension(display, "GLX", &opcode, &event, &error) != 0;
    return hasOpenGl ? "" : "the display does not support OpenGL";
#else
    return {};
#endif
}

bool runWindow(GameScreen& screen) {
    Window window(screen);
    if (!window.isOpen()) {
        return false;
    }
    window.run();
    return true;
}

} // namespace hangman
