#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../apps/arguments.hpp"
#include "../apps/output.hpp"
#include "camera.hpp"
#include "display_check.hpp"
#include "pacer.hpp"
#include "palette.hpp"
#include "stroke_text.hpp"
#include "version.hpp"

namespace {

using namespace verlet;
using namespace verlet::apps;
using namespace verlet::viewer;

using Clock = std::chrono::steady_clock;

constexpr double longest_physics_ms = 100.0;  // per picture

constexpr const char* key_help =
    "SPACE       stop / continue adding discs\n"
    "P           pause / continue\n"
    "N           one frame while paused\n"
    "R           start the scene again\n"
    "+ / -       simulated time faster / slower\n"
    "S           60 pictures per second on / off\n"
    "C           colour by order / by speed\n"
    "MOUSE DRAG  move the view\n"
    "WHEEL       zoom at the pointer\n"
    "F           show the whole box\n"
    "H           show / hide this help\n"
    "ESC         quit";

sf::Color to_sf(Rgb c) { return {c.r, c.g, c.b}; }

Vec2 pixel(int x, int y) { return {static_cast<double>(x), static_cast<double>(y)}; }

sf::Vector2f to_sf(Vec2 v) { return {static_cast<float>(v.x), static_cast<float>(v.y)}; }

/// A white disc with a soft edge and a darker rim, to be coloured when it is drawn.
sf::Texture disc_texture() {
    constexpr unsigned size = 64;
    sf::Image image;
    image.create(size, size, sf::Color(255, 255, 255, 0));
    for (unsigned y = 0; y < size; ++y) {
        for (unsigned x = 0; x < size; ++x) {
            const double middle = 0.5 * (size - 1);
            const double distance = std::hypot(x - middle, y - middle) / (0.5 * size);
            const double cover = std::clamp((1.0 - distance) * 0.5 * size, 0.0, 1.0);
            const double light = distance < 0.8 ? 1.0 : 1.0 - 2.0 * (distance - 0.8);
            const auto grey = static_cast<sf::Uint8>(255 * std::clamp(light, 0.0, 1.0));
            image.setPixel(x, y, sf::Color(grey, grey, grey, static_cast<sf::Uint8>(255 * cover)));
        }
    }
    sf::Texture texture;
    if (!texture.loadFromImage(image)) throw std::runtime_error("cannot create a texture");
    texture.setSmooth(true);
    // Without smaller copies the discs would flicker when the whole box is visible.
    (void)texture.generateMipmap();
    return texture;
}

/// Average duration of something that happens once per picture, refreshed twice per second.
class Stopwatch {
public:
    void add(double milliseconds, double elapsed_seconds) {
        sum_ += milliseconds;
        time_ += elapsed_seconds;
        ++count_;
        if (time_ < 0.5) return;
        shown_ = sum_ / count_;
        sum_ = time_ = 0.0;
        count_ = 0;
    }
    double milliseconds() const { return shown_; }

private:
    double sum_ = 0.0;
    double time_ = 0.0;
    int count_ = 0;
    double shown_ = 0.0;
};

double milliseconds_since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct ViewerOptions {
    SceneOptions scene;
    long long frames = 0;  // 0: until the window is closed
    std::optional<std::string> screenshot;
};

class Viewer {
public:
    Viewer(const ViewerOptions& options, TaskPool& pool)
        : options_(options),
          pool_(pool),
          scene_(std::in_place, options.scene, pool),
          pacer_(options.scene.settings.frame_seconds),
          camera_({1, 1}, {options.scene.settings.width, options.scene.settings.height}) {
        const sf::VideoMode desktop = sf::VideoMode::getDesktopMode();
        const sf::VideoMode mode(std::min(desktop.width, std::max(640u, desktop.width * 4 / 5)),
                                 std::min(desktop.height, std::max(400u, desktop.height * 4 / 5)));
        window_.create(mode, "verlet-view");
        if (!window_.isOpen()) throw std::runtime_error("cannot open a window");
        window_.setFramerateLimit(60);
        window_.setKeyRepeatEnabled(false);  // a key that is held down must not switch something on and off
        resize(window_.getSize().x, window_.getSize().y);
        disc_ = disc_texture();
    }

    void run() {
        Clock::time_point last = Clock::now();
        while (window_.isOpen()) {
            sf::Event event;
            while (window_.pollEvent(event)) handle(event);
            if (!window_.isOpen()) break;

            const Clock::time_point now = Clock::now();
            const double elapsed = std::chrono::duration<double>(now - last).count();
            last = now;
            int frames = 0;
            if (options_.frames > 0) {
                frames = 1;  // a counted run shows every frame, however long that takes
            } else if (!paused_) {
                frames = pacer_.frames_due(elapsed, speed_);
            } else {
                frames = single_frame_ ? 1 : 0;
            }
            single_frame_ = false;
            // Not all of them if that would freeze the window.
            int done = 0;
            while (done < frames && (done == 0 || milliseconds_since(now) < longest_physics_ms)) {
                scene_->advance_frame();
                ++done;
            }
            if (options_.frames == 0 && !paused_) pacer_.carried_out(done);
            if (done > 0) physics_time_.add(milliseconds_since(now) / done, elapsed);

            const Clock::time_point drawing = Clock::now();
            draw();
            drawing_time_.add(milliseconds_since(drawing), elapsed);
            show_title(elapsed);
            const bool last_picture =
                options_.frames > 0 && scene_->frames_done() >= static_cast<std::uint64_t>(options_.frames);
            if (last_picture) save_screenshot();
            window_.display();
            if (last_picture) return;
        }
        if (options_.screenshot && !screenshot_saved_) {
            throw std::runtime_error("the window was closed before the last picture, nothing saved");
        }
    }

    const Scene& scene() const { return *scene_; }

private:
    void resize(unsigned width, unsigned height) {
        camera_.resize({static_cast<double>(width), static_cast<double>(height)});
        // One unit of the view is one pixel, so a new window size never stretches the picture.
        window_.setView(sf::View(sf::FloatRect(0, 0, static_cast<float>(width), static_cast<float>(height))));
    }

    void handle(const sf::Event& event) {
        switch (event.type) {
            case sf::Event::Closed: window_.close(); break;
            case sf::Event::Resized: resize(event.size.width, event.size.height); break;
            case sf::Event::KeyPressed: handle_key(event.key.code); break;
            case sf::Event::TextEntered:
                // As text, because '+' and '-' lie on other keys on other keyboards.
                if (event.text.unicode == '+') speed_ = std::min(speed_ * 2, 8.0);
                if (event.text.unicode == '-') speed_ = std::max(speed_ / 2, 0.0625);
                break;
            case sf::Event::MouseWheelScrolled:
                if (event.mouseWheelScroll.wheel != sf::Mouse::VerticalWheel) break;
                camera_.zoom(std::pow(1.2, event.mouseWheelScroll.delta),
                             pixel(event.mouseWheelScroll.x, event.mouseWheelScroll.y));
                break;
            case sf::Event::MouseButtonPressed:
                if (event.mouseButton.button == sf::Mouse::Left) {
                    drag_from_ = pixel(event.mouseButton.x, event.mouseButton.y);
                }
                break;
            case sf::Event::MouseButtonReleased:
                if (event.mouseButton.button == sf::Mouse::Left) drag_from_.reset();
                break;
            case sf::Event::MouseMoved:
                if (drag_from_) {
                    const Vec2 to = pixel(event.mouseMove.x, event.mouseMove.y);
                    camera_.drag(to - *drag_from_);
                    drag_from_ = to;
                }
                break;
            default: break;
        }
    }

    void handle_key(sf::Keyboard::Key key) {
        switch (key) {
            case sf::Keyboard::Escape: window_.close(); break;
            case sf::Keyboard::Space: scene_->paused_adding = !scene_->paused_adding; break;
            case sf::Keyboard::S:
                limited_ = !limited_;
                window_.setFramerateLimit(limited_ ? 60 : 0);
                break;
            case sf::Keyboard::P:
                paused_ = !paused_;
                pacer_.reset();
                break;
            case sf::Keyboard::N: single_frame_ = paused_; break;
            case sf::Keyboard::R:
                scene_.emplace(options_.scene, pool_);
                pacer_.reset();
                break;
            case sf::Keyboard::C: by_speed_ = !by_speed_; break;
            case sf::Keyboard::F: camera_.fit(); break;
            case sf::Keyboard::H: help_ = !help_; break;
            default: break;
        }
    }

    void draw() {
        window_.clear(sf::Color(12, 14, 20));
        const Settings& s = options_.scene.settings;
        sf::RectangleShape box(to_sf(camera_.to_pixel({s.width, s.height}) - camera_.to_pixel({0, 0})));
        box.setPosition(to_sf(camera_.to_pixel({0, 0})));
        box.setFillColor(sf::Color(30, 34, 46));
        box.setOutlineColor(sf::Color(120, 130, 150));
        box.setOutlineThickness(2);
        window_.draw(box);
        draw_discs();
        draw_panel(help_ ? key_help : "H: HELP");
    }

    void draw_discs() {
        const World& world = scene_->world();
        const double fastest = by_speed_ ? std::max(world.max_disc_speed(), 1.0) : 1.0;
        const double radius = std::max(options_.scene.settings.radius * camera_.scale(), 0.5);  // never invisible
        const Vec2 window = camera_.window();
        const float side = static_cast<float>(disc_.getSize().x);
        corners_.clear();
        for (World::Id id = 0; id < world.size(); ++id) {
            const Vec2 middle = camera_.to_pixel(world.position(id));
            if (middle.x < -radius || middle.x > window.x + radius || middle.y < -radius ||
                middle.y > window.y + radius) {
                continue;
            }
            const Vec2 v = world.velocity(id);
            const sf::Color colour = to_sf(by_speed_ ? colour_by_speed(std::sqrt(dot(v, v)), fastest)
                                                     : colour_by_order(id, colour_period_));
            const sf::Vector2f low = to_sf(middle - Vec2{radius, radius});
            const sf::Vector2f high = to_sf(middle + Vec2{radius, radius});
            const sf::Vertex corners[4] = {{low, colour, {0, 0}},
                                           {{high.x, low.y}, colour, {side, 0}},
                                           {high, colour, {side, side}},
                                           {{low.x, high.y}, colour, {0, side}}};
            for (const int k : {0, 1, 2, 0, 2, 3}) corners_.push_back(corners[k]);
        }
        if (!corners_.empty()) window_.draw(corners_.data(), corners_.size(), sf::Triangles, &disc_);
    }

    /// Text on a dark panel, so that it can be read in front of any picture.
    void draw_panel(std::string_view text) {
        constexpr float unit = 2.4f;
        constexpr float edge = 10.0f;
        const std::vector<Stroke> strokes = strokes_of(text, 2 * edge, 2 * edge, unit);
        float right = 0;
        float bottom = 0;
        for (const Stroke& s : strokes) {
            right = std::max({right, s.x1, s.x2});
            bottom = std::max({bottom, s.y1, s.y2});
        }
        const auto [window_width, window_height] = window_.getView().getSize();
        const float scale = scale_to_fit(right + 2 * edge, bottom + 2 * edge, window_width, window_height);
        sf::RenderStates states;
        states.transform.scale(scale, scale);
        sf::RectangleShape panel({right, bottom});
        panel.setPosition(edge, edge);
        panel.setFillColor(sf::Color(10, 12, 18, 215));
        window_.draw(panel, states);
        std::vector<sf::Vertex> corners;
        for (const Stroke& s : strokes) {
            // Lines thinner than a pixel would have gaps.
            const std::array<Corner, 4> outline = outline_of(s, std::max(1.8f, 1.2f / scale));
            for (const std::size_t k : {0u, 1u, 2u, 0u, 2u, 3u}) {
                corners.emplace_back(sf::Vector2f(outline[k].x, outline[k].y), sf::Color(235, 238, 245));
            }
        }
        window_.draw(corners.data(), corners.size(), sf::Triangles, states);
    }

    void show_title(double elapsed) {
        title_age_ += elapsed;
        if (title_age_ < 0.25 && !title_.empty()) return;
        title_age_ = 0.0;
        std::string title = std::string("verlet-view: ") + name_of(options_.scene.kind) + " | " +
                            std::to_string(scene_->world().size()) + " discs | " +
                            rounded_text(scene_->world().seconds(), 1) + " s at " + number_text(speed_) +
                            "x | physics " + rounded_text(physics_time_.milliseconds(), 1) + " ms/frame, drawing " +
                            rounded_text(drawing_time_.milliseconds(), 1) + " ms";
        if (scene_->paused_adding) title += " | not adding";
        if (paused_) title += " | paused";
        if (scene_->world().longest_move() > World::safe_move) title += " | discs too fast for so few steps";
        if (!paused_ && options_.frames == 0 && pacer_.behind()) {
            title += " | too slow: " + rounded_text(100 * pacer_.achieved(), 0) + " % of the speed";
        }
        if (title == title_) return;
        title_ = title;
        window_.setTitle(title_);
    }

    void save_screenshot() {
        if (!options_.screenshot) return;
        sf::Texture copy;
        const sf::Vector2u size = window_.getSize();
        if (!copy.create(size.x, size.y)) throw std::runtime_error("cannot copy the picture");
        copy.update(window_);
        if (!copy.copyToImage().saveToFile(*options_.screenshot)) {
            throw std::runtime_error("cannot write the picture '" + *options_.screenshot + "'");
        }
        screenshot_saved_ = true;
    }

    ViewerOptions options_;
    TaskPool& pool_;
    std::optional<Scene> scene_;
    Pacer pacer_;
    Camera camera_;
    sf::RenderWindow window_;
    sf::Texture disc_;
    std::vector<sf::Vertex> corners_;
    Stopwatch physics_time_;
    Stopwatch drawing_time_;
    std::string title_;
    double title_age_ = 0.0;
    std::optional<Vec2> drag_from_;
    double speed_ = 1.0;
    std::uint64_t colour_period_ = std::max<std::uint64_t>(options_.scene.discs / 2, 100);
    bool limited_ = true;
    bool paused_ = false;
    bool single_frame_ = false;
    bool by_speed_ = false;
    bool help_ = false;
    bool screenshot_saved_ = false;
};

/// The formats that SFML can write.
bool is_picture_name(std::string name) {
    for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    for (const std::string_view ending : {".png", ".bmp", ".tga", ".jpg", ".jpeg"}) {
        if (name.size() > ending.size() && name.compare(name.size() - ending.size(), ending.size(), ending) == 0) {
            return true;
        }
    }
    return false;
}

void print_help() {
    std::cout << "Usage: verlet-view [options]\n"
                 "Shows falling and piling discs in a window.\n\n"
              << SceneArguments::help()
              << "Window:\n"
                 "  --frames N          show N frames one by one, then stop and print the report\n"
                 "  --screenshot FILE   with --frames: save the last picture (.png, .bmp, .tga or .jpg)\n"
                 "  --help, --version\n\n"
                 "Keys and mouse:\n"
              << key_help
              << "\n\nExit status: 0 success, 1 no display or another failure, 2 wrong usage.\n";
}

int view(Arguments& arguments) {
    SceneArguments scene_arguments;
    ViewerOptions options;
    while (const std::optional<std::string> option = arguments.next()) {
        if (scene_arguments.take(*option, arguments)) continue;
        if (*option == "--frames") {
            options.frames = static_cast<long long>(parse_integer(*option, arguments.value(), 1, 10'000'000));
        } else if (*option == "--screenshot") {
            options.screenshot = arguments.value();
            if (!is_picture_name(*options.screenshot)) {
                throw UsageError("--screenshot needs a name that ends in .png, .bmp, .tga or .jpg, not '" +
                                 *options.screenshot + "'");
            }
        } else if (*option == "--help") {
            print_help();
            return exit_ok;
        } else if (*option == "--version") {
            std::cout << "verlet-view " << version << '\n';
            return exit_ok;
        } else {
            throw UsageError("unknown option '" + *option + "'");
        }
    }
    if (options.screenshot && options.frames == 0) throw UsageError("--screenshot needs --frames");
    options.scene = scene_arguments.options();

    // Before the thread pool exists, because this check may start a second process.
    std::optional<DisplayCheck> display(std::in_place);

    TaskPool pool(scene_arguments.threads());
    try {
        const Scene trial(options.scene, pool);
    } catch (const std::invalid_argument& error) {
        throw UsageError(error.what());
    }
    if (!display->works()) {
        throw std::runtime_error("no display with OpenGL available; verlet-run works without a window");
    }

    Viewer viewer(options, pool);
    display.reset();
    viewer.run();
    write_report(std::cout, viewer.scene(), pool.size());
    if (!std::cout.flush()) throw std::runtime_error("cannot write the report");
    if (const std::string warning = speed_warning(viewer.scene().world()); !warning.empty()) {
        std::cerr << "verlet-view: " << warning << '\n';
    }
    return exit_ok;
}

}  // namespace

int main(int argc, char** argv) { return run_program("verlet-view", view, argc, argv); }
