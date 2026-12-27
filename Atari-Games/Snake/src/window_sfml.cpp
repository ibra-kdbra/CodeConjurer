#include "window.h"

#include "tones.h"

#include <SFML/Graphics.hpp>
#ifdef SNAKE_WITH_SOUND
#include <SFML/Audio.hpp>
#endif

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <vector>

#if defined(__unix__) && !defined(__APPLE__)
#include <dlfcn.h>
#endif
#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace snake {

namespace {

/// Collects what SFML writes to standard error and drops what the libraries below it write there, so that the program
/// can say in its own words what is missing.
class QuietSfml {
public:
    QuietSfml() : before_(sf::err().rdbuf(text_.rdbuf()))
    {
#if defined(__unix__) || defined(__APPLE__)
        std::cerr.flush();
        const int nowhere = open("/dev/null", O_WRONLY | O_CLOEXEC);
        saved_ = nowhere >= 0 ? fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3) : -1;
        if (saved_ >= 0)
            dup2(nowhere, STDERR_FILENO);
        if (nowhere >= 0)
            close(nowhere);
#endif
    }
    ~QuietSfml()
    {
#if defined(__unix__) || defined(__APPLE__)
        if (saved_ >= 0) {
            dup2(saved_, STDERR_FILENO);
            close(saved_);
        }
#endif
        sf::err().rdbuf(before_);
    }
    QuietSfml(const QuietSfml&) = delete;
    QuietSfml& operator=(const QuietSfml&) = delete;
    bool complained() const { return !text_.str().empty(); }

private:
    std::ostringstream text_;
    std::streambuf* before_;
#if defined(__unix__) || defined(__APPLE__)
    int saved_ = -1;
#endif
};

/// SFML ends the whole program if there is no X display, so this has to be known before. The connection stays open
/// until SFML has its own one: some servers start again when their last program leaves.
class Display {
public:
#if defined(__unix__) && !defined(__APPLE__)
    Display() : library_(dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL))
    {
        using Open = void* (*)(const char*);
        const auto open = library_ != nullptr ? reinterpret_cast<Open>(dlsym(library_, "XOpenDisplay")) : nullptr;
        if (open != nullptr)
            connection_ = open(nullptr);
    }
    ~Display()
    {
        using Close = int (*)(void*);
        if (connection_ != nullptr)
            if (const auto close = reinterpret_cast<Close>(dlsym(library_, "XCloseDisplay")))
                close(connection_);
        if (library_ != nullptr)
            dlclose(library_);
    }
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;
    /// Without the library of X11, SFML must have been built for something else.
    bool available() const { return library_ == nullptr || connection_ != nullptr; }

private:
    void* library_;
    void* connection_ = nullptr;
#else
    bool available() const { return true; }
#endif
};

#ifdef SNAKE_WITH_SOUND
class Speaker {
public:
    Speaker()
    {
        {
            const QuietSfml quiet;
            for (const Sound sound : {Sound::move, Sound::choose, Sound::eat, Sound::crash, Sound::win}) {
                const std::vector<std::int16_t> samples = tone(sound);
                Voice& voice = voices_[sound];
                works_ = voice.samples.loadFromSamples(samples.data(), samples.size(), 1, tone_rate) && works_;
                voice.player.setBuffer(voice.samples);
            }
            works_ = works_ && !quiet.complained();
        }
        if (!works_)
            std::cerr << "snake: note: there is no sound device, the game is silent\n";
    }
    ~Speaker()
    {
        const QuietSfml quiet; // without a device SFML complains about every sound that it takes back
        voices_.clear();
    }
    Speaker(const Speaker&) = delete;
    Speaker& operator=(const Speaker&) = delete;

    void play(Sound sound)
    {
        if (works_)
            voices_.at(sound).player.play();
    }

private:
    struct Voice {
        sf::SoundBuffer samples;
        sf::Sound player;
    };
    std::map<Sound, Voice> voices_;
    bool works_ = true;
};
#else
class Speaker {
public:
    void play(Sound) {}
};
#endif

Key key_of(sf::Keyboard::Key code)
{
    switch (code) {
    case sf::Keyboard::Up:
    case sf::Keyboard::W:
        return Key::up;
    case sf::Keyboard::Down:
    case sf::Keyboard::S:
        return Key::down;
    case sf::Keyboard::Left:
    case sf::Keyboard::A:
        return Key::left;
    case sf::Keyboard::Right:
    case sf::Keyboard::D:
        return Key::right;
    case sf::Keyboard::Enter:
        return Key::confirm;
    case sf::Keyboard::Space:
        return Key::space;
    case sf::Keyboard::P:
        return Key::pause;
    case sf::Keyboard::Escape:
        return Key::back;
    default:
        return Key::other;
    }
}

void handle(const sf::Event& event, sf::RenderWindow& window, Interface& interface)
{
    switch (event.type) {
    case sf::Event::Closed:
        window.close();
        break;
    case sf::Event::Resized: {
        const auto width = static_cast<float>(event.size.width), height = static_cast<float>(event.size.height);
        window.setView(sf::View(sf::FloatRect(0, 0, width, height)));
        interface.resize(width, height);
        break;
    }
    case sf::Event::LostFocus:
        interface.lose_focus();
        break;
    case sf::Event::KeyPressed: // not when it is released: the snake turns at once
        interface.press(key_of(event.key.code));
        break;
    case sf::Event::MouseMoved:
        interface.point(static_cast<float>(event.mouseMove.x), static_cast<float>(event.mouseMove.y));
        break;
    case sf::Event::MouseButtonPressed:
        if (event.mouseButton.button == sf::Mouse::Left)
            interface.click(static_cast<float>(event.mouseButton.x), static_cast<float>(event.mouseButton.y));
        break;
    default:
        break;
    }
}

void show(sf::RenderWindow& window, const Interface& interface)
{
    Canvas canvas;
    interface.draw(canvas);
    sf::VertexArray corners(sf::Quads);
    for (const Shape& shape : canvas.shapes()) {
        const sf::Color colour(shape.colour.red, shape.colour.green, shape.colour.blue, shape.colour.opacity);
        for (const Point& point : shape.corners)
            corners.append(sf::Vertex(sf::Vector2f(point.x, point.y), colour));
    }
    window.clear();
    window.draw(corners);
    window.display();
}

} // namespace

WindowResult run_window(Interface& interface)
{
    const Display display;
    if (!display.available()) {
        std::cerr << "snake: there is no display; --simulate plays without one\n";
        return WindowResult::no_display;
    }
    sf::RenderWindow window;
    {
        const QuietSfml quiet;
        const sf::VideoMode desktop = sf::VideoMode::getDesktopMode();
        const unsigned side = std::min(800u, std::max(200u, std::min(desktop.width, desktop.height) * 9 / 10));
        window.create(sf::VideoMode(side, side), "Snake", sf::Style::Default);
    }
    if (!window.isOpen()) {
        std::cerr << "snake: the display cannot show a window with OpenGL; --simulate plays without one\n";
        return WindowResult::no_display;
    }
    window.setKeyRepeatEnabled(false);
    window.setFramerateLimit(120);
    interface.resize(static_cast<float>(window.getSize().x), static_cast<float>(window.getSize().y));

    std::optional<Speaker> speaker; // not before the first sound: without sounds no device is needed
    sf::Clock clock;
    while (window.isOpen() && !interface.ended()) {
        sf::Event event;
        if (!interface.moves()) {
            // Nothing changes by itself, so the program can sleep until something happens.
            if (window.waitEvent(event))
                handle(event, window, interface);
            clock.restart();
        }
        while (window.isOpen() && window.pollEvent(event))
            handle(event, window, interface);
        interface.pass(static_cast<double>(clock.restart().asSeconds()));
        for (const Sound sound : interface.take_sounds()) {
            if (!speaker)
                speaker.emplace();
            speaker->play(sound);
        }
        if (window.isOpen())
            show(window, interface);
    }
    return WindowResult::done;
}

} // namespace snake
