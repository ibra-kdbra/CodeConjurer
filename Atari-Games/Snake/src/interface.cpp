#include "interface.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace snake {

namespace {

/// All pages except the field itself are laid out on a panel of this many units, which always fits into the window.
constexpr float panel_width = 60;
constexpr float panel_height = 45;

constexpr float bar_height = 3.4F; // the line with the points

/// Steps through the values of an enumeration in a circle.
template <typename Value>
Value cycle(Value value, int change, int count)
{
    return static_cast<Value>((static_cast<int>(value) + change + count) % count);
}

float between(float from, float to, float part)
{
    return from + (to - from) * part;
}

std::string shortened(const std::string& text, std::size_t characters)
{
    if (character_count(text) <= characters)
        return text;
    std::string result;
    for (const char byte : text) {
        if ((static_cast<unsigned char>(byte) & 0xC0u) != 0x80u && characters-- == 0)
            break;
        result += byte;
    }
    return result;
}

} // namespace

Interface::Interface(Start start, Keeper& keeper) : start_(std::move(start)), keeper_(keeper)
{
    settings_.chosen = keeper.settings();
    settings_.steps_per_second = start_.steps_per_second;
    settings_.field = start_.field;
    settings_.chosen.open_edges = settings_.chosen.open_edges || start_.open_edges;
    settings_.chosen.sound = settings_.chosen.sound && !start_.mute;
}

// ---- pages and their entries ----

std::vector<Interface::Choice> Interface::choices() const
{
    switch (page_) {
    case Page::main_menu:
        return {Choice::new_game, Choice::leaderboard, Choice::settings, Choice::exit};
    case Page::paused:
        return {Choice::resume};
    case Page::game_menu:
        return {Choice::resume, Choice::restart, Choice::main_menu};
    case Page::result:
        return {Choice::play_again, Choice::leaderboard, Choice::main_menu};
    case Page::leaderboard:
        return {Choice::back};
    case Page::settings:
        return {Choice::speed, Choice::edges, Choice::size, Choice::sound, Choice::back};
    case Page::game:
        break;
    }
    return {};
}

std::string Interface::label(Choice choice) const
{
    switch (choice) {
    case Choice::new_game:
        return "New Game";
    case Choice::leaderboard:
        return "Leaderboard";
    case Choice::settings:
        return "Settings";
    case Choice::exit:
        return "Exit";
    case Choice::resume:
        return "Continue";
    case Choice::restart:
        return "Restart";
    case Choice::main_menu:
        return "Main menu";
    case Choice::play_again:
        return "Play again";
    case Choice::speed:
        return "Speed: "
               + (settings_.steps_per_second ? std::to_string(*settings_.steps_per_second) + " per second"
                                             : name_of(settings_.chosen.speed));
    case Choice::edges:
        return std::string("Edges: ") + (settings_.chosen.open_edges ? "open" : "deadly");
    case Choice::size: {
        const Field field = settings_.playing_field();
        return "Field: " + (settings_.field ? "" : name_of(settings_.chosen.size) + " ") + std::to_string(field.width)
               + "x" + std::to_string(field.height);
    }
    case Choice::sound:
        return std::string("Sound: ") + (settings_.chosen.sound ? "on" : "off");
    case Choice::back:
        return "Back";
    }
    return {};
}

std::vector<std::string> Interface::entries() const
{
    std::vector<std::string> texts;
    for (const Choice choice : choices())
        texts.push_back(label(choice));
    return texts;
}

float Interface::unit() const
{
    return std::min(width_ / panel_width, height_ / panel_height);
}

Point Interface::panel() const
{
    return {(width_ - panel_width * unit()) / 2, (height_ - panel_height * unit()) / 2};
}

Rectangle Interface::entry_area(std::size_t index) const
{
    float top = 15, width = 30;
    switch (page_) {
    case Page::settings:
        top = 12;
        width = 40;
        break;
    case Page::leaderboard:
        top = 39;
        break;
    case Page::result:
        top = 27;
        break;
    case Page::paused:
        top = 25;
        break;
    default:
        break;
    }
    const float u = unit();
    const Point origin = panel();
    return {origin.x + (panel_width - width) / 2 * u, origin.y + (top + 5 * static_cast<float>(index)) * u, width * u,
            4 * u};
}

void Interface::open(Page page)
{
    page_ = page;
    selected_ = 0;
}

// ---- input ----

void Interface::resize(float width, float height)
{
    width_ = std::max(1.0F, width);
    height_ = std::max(1.0F, height);
}

void Interface::press(Key key)
{
    if (page_ == Page::game) {
        switch (key) {
        case Key::up:
        case Key::down:
        case Key::left:
        case Key::right:
            course_->turn(key == Key::up      ? Direction::up
                          : key == Key::down  ? Direction::down
                          : key == Key::left  ? Direction::left
                                              : Direction::right);
            waiting_ = false;
            break;
        case Key::space:
        case Key::confirm:
        case Key::pause:
            if (waiting_)
                waiting_ = false;
            else if (key != Key::confirm)
                open(Page::paused);
            break;
        case Key::back:
            open(Page::game_menu);
            break;
        case Key::other:
            break;
        }
        return;
    }
    if (page_ == Page::result && rest_ > 0)
        return;

    const std::vector<Choice> available = choices();
    const std::size_t before = selected_;
    switch (key) {
    case Key::up:
        selected_ = (selected_ + available.size() - 1) % available.size();
        break;
    case Key::down:
        selected_ = (selected_ + 1) % available.size();
        break;
    case Key::left:
    case Key::right:
        if (page_ == Page::settings)
            choose(available[selected_], key == Key::left ? -1 : 1);
        return;
    case Key::confirm:
    case Key::space:
        choose(available[selected_], 0);
        return;
    case Key::pause:
        if (page_ == Page::paused)
            choose(Choice::resume, 0);
        return;
    case Key::back:
        if (page_ == Page::paused)
            open(Page::game_menu);
        else if (page_ == Page::game_menu)
            choose(Choice::resume, 0);
        else if (page_ == Page::settings || page_ == Page::leaderboard)
            choose(Choice::back, 0);
        else if (page_ == Page::result)
            choose(Choice::main_menu, 0);
        return;
    case Key::other:
        return;
    }
    if (selected_ != before)
        sounds_.push_back(Sound::move);
}

void Interface::point(float x, float y)
{
    const std::size_t count = choices().size();
    for (std::size_t i = 0; i < count; ++i) {
        if (entry_area(i).contains(x, y) && selected_ != i) {
            selected_ = i;
            sounds_.push_back(Sound::move);
        }
    }
}

void Interface::click(float x, float y)
{
    if (page_ == Page::result && rest_ > 0)
        return;
    const std::vector<Choice> available = choices();
    for (std::size_t i = 0; i < available.size(); ++i) {
        if (entry_area(i).contains(x, y)) {
            selected_ = i;
            choose(available[i], 0);
            return;
        }
    }
}

void Interface::lose_focus()
{
    if (page_ == Page::game && !waiting_)
        open(Page::paused);
}

/// `change` is -1 or 1 for the left and right arrow, 0 for Return and the mouse.
void Interface::choose(Choice choice, int change)
{
    if (change != 0 && choice == Choice::back)
        return;
    sounds_.push_back(Sound::choose);
    switch (choice) {
    case Choice::new_game:
    case Choice::restart:
    case Choice::play_again:
        begin_game();
        break;
    case Choice::leaderboard:
        before_leaderboard_ = page_;
        open(Page::leaderboard);
        break;
    case Choice::settings:
        open(Page::settings);
        break;
    case Choice::exit:
        ended_ = true;
        break;
    case Choice::resume:
        open(Page::game);
        break;
    case Choice::main_menu:
        course_.reset();
        open(Page::main_menu);
        break;
    case Choice::speed:
    case Choice::edges:
    case Choice::size:
    case Choice::sound:
        change_setting(choice, change == 0 ? 1 : change);
        break;
    case Choice::back:
        open(page_ == Page::leaderboard ? before_leaderboard_ : Page::main_menu);
        break;
    }
}

/// Changes a setting for now and in the file. A value from the command line is only replaced, never stored.
void Interface::change_setting(Choice choice, int change)
{
    Settings stored = keeper_.settings();
    Settings& chosen = settings_.chosen;
    switch (choice) {
    case Choice::speed:
        if (settings_.steps_per_second)
            settings_.steps_per_second.reset();
        else
            chosen.speed = cycle(chosen.speed, change, 4);
        stored.speed = chosen.speed;
        break;
    case Choice::size:
        if (settings_.field)
            settings_.field.reset();
        else
            chosen.size = cycle(chosen.size, change, 3);
        stored.size = chosen.size;
        break;
    case Choice::edges:
        stored.open_edges = chosen.open_edges = !chosen.open_edges;
        break;
    case Choice::sound:
        stored.sound = chosen.sound = !chosen.sound;
        break;
    default:
        return;
    }
    if (!(stored == keeper_.settings()))
        keeper_.store(stored);
}

// ---- the game ----

void Interface::begin_game()
{
    // Every game of a session gets its own seed; the first one gets the seed of the command line.
    course_.emplace(settings_.playing_field(), start_.seed + games_++);
    waiting_ = true;
    pace_.start();
    open(Page::game);
}

void Interface::pass(double seconds)
{
    rest_ = std::max(0.0, rest_ - seconds);
    if (page_ != Page::game || waiting_)
        return;
    for (int due = pace_.pass(seconds, settings_.speed(course_->length())); due > 0; --due) {
        const int length = course_->length();
        course_->step();
        if (course_->length() > length)
            sounds_.push_back(Sound::eat);
        if (course_->ending() != Ending::none) {
            finish_game();
            return;
        }
    }
}

void Interface::finish_game()
{
    sounds_.push_back(course_->ending() == Ending::full ? Sound::win : Sound::crash);
    place_.reset();
    stored_ = true;
    if (course_->points() > 0) {
        const int failures = keeper_.failures();
        place_ = keeper_.add({course_->points(), course_->length(), settings_.description(), date_now(), start_.name});
        stored_ = keeper_.failures() == failures;
    }
    rest_ = rest_after_end;
    open(Page::result);
}

bool Interface::moves() const
{
    return (page_ == Page::game && !waiting_) || rest_ > 0;
}

std::vector<Sound> Interface::take_sounds()
{
    std::vector<Sound> sounds = std::exchange(sounds_, {});
    if (!settings_.chosen.sound)
        sounds.clear();
    return sounds;
}

// ---- drawing ----

Rectangle Interface::field_area() const
{
    const float u = unit();
    const float top = bar_height * u, margin = 0.8F * u;
    const float room_x = std::max(1.0F, width_ - 2 * margin), room_y = std::max(1.0F, height_ - top - margin);
    const auto columns = static_cast<float>(course_->field().width), rows = static_cast<float>(course_->field().height);
    float cell = std::min(room_x / columns, room_y / rows);
    if (cell >= 3)
        cell = std::floor(cell); // all cells get the same number of pixels
    return {std::floor((width_ - cell * columns) / 2), std::floor(top + (room_y - cell * rows) / 2), cell * columns,
            cell * rows};
}

Rectangle Interface::cell_area(Cell cell) const
{
    const Rectangle area = field_area();
    const float size = area.width / static_cast<float>(course_->field().width);
    return {area.x + size * static_cast<float>(cell.x), area.y + size * static_cast<float>(cell.y), size, size};
}

void Interface::draw(Canvas& canvas) const
{
    canvas.rectangle({0, 0, width_, height_}, colours::ground);
    if (page_ == Page::main_menu) {
        draw_main_menu(canvas);
    } else if (page_ == Page::leaderboard) {
        draw_leaderboard(canvas);
    } else if (page_ == Page::settings) {
        const float u = unit();
        canvas.centred_text(width_ / 2, panel().y + 4 * u, 4 * u, "Settings", colours::title);
        canvas.centred_text(width_ / 2, panel().y + 40 * u, 1.3F * u, "left and right change a value", colours::quiet_text);
    } else {
        draw_game(canvas);
        if (page_ != Page::game)
            canvas.rectangle({0, 0, width_, height_}, colours::veil);
        const float u = unit(), top = panel().y;
        if (page_ == Page::game_menu) {
            canvas.centred_text(width_ / 2, top + 7 * u, 4 * u, "Snake", colours::title);
        } else if (page_ == Page::paused) {
            canvas.centred_text(width_ / 2, top + 11 * u, 5 * u, "Paused", colours::title);
            canvas.centred_text(width_ / 2, top + 19 * u, 1.4F * u, "P or space goes on, Escape opens the menu",
                                colours::quiet_text);
        } else if (page_ == Page::result) {
            draw_result(canvas);
        }
    }
    draw_entries(canvas);
}

void Interface::draw_entries(Canvas& canvas) const
{
    const std::vector<std::string> texts = entries();
    for (std::size_t i = 0; i < texts.size(); ++i) {
        const Rectangle area = entry_area(i);
        canvas.rectangle(area, i == selected_ ? colours::selected_entry : colours::entry);
        if (i == selected_) // colour is not the only sign
            canvas.rectangle({area.x, area.y, area.height / 8, area.height}, colours::title);
        canvas.centred_text(area.x + area.width / 2, area.y + area.height * 0.25F, area.height * 0.5F, texts[i],
                            colours::text);
    }
}

void Interface::draw_main_menu(Canvas& canvas) const
{
    const float u = unit(), top = panel().y, middle = width_ / 2;
    canvas.centred_text(middle, top + 4.5F * u, 6 * u, "Snake", colours::title);
    canvas.centred_text(middle, top + 37 * u, 1.4F * u, "Arrow keys or W A S D turn the snake.", colours::quiet_text);
    canvas.centred_text(middle, top + 39.5F * u, 1.4F * u, "P or space pauses, Escape opens a menu.",
                        colours::quiet_text);
    canvas.centred_text(middle, top + 42 * u, 1.4F * u, "Here: arrow keys and Return, or the mouse.",
                        colours::quiet_text);
}

void Interface::draw_leaderboard(Canvas& canvas) const
{
    const float u = unit(), size = 1.35F * u;
    const Point origin = panel();
    canvas.centred_text(width_ / 2, origin.y + 2.5F * u, 3.5F * u, "Leaderboard", colours::title);
    const std::vector<Record>& records = keeper_.leaderboard().records();
    if (records.empty()) {
        canvas.centred_text(width_ / 2, origin.y + 20 * u, 1.6F * u, "No results yet.", colours::text);
        return;
    }
    const auto row = [&](float y, Colour colour, const std::string& rank, const std::string& name,
                         const std::string& points, const std::string& length, const std::string& settings,
                         const std::string& date) {
        canvas.right_text(origin.x + 2.8F * u, y, size, rank, colour);
        canvas.text(origin.x + 4 * u, y, size, shortened(name, 14), colour);
        canvas.right_text(origin.x + 22 * u, y, size, points, colour);
        canvas.right_text(origin.x + 28.5F * u, y, size, length, colour);
        canvas.text(origin.x + 30 * u, y, size, shortened(settings, 21), colour);
        canvas.text(origin.x + 50.3F * u, y, size, shortened(date, 10), colour);
    };
    row(origin.y + 8 * u, colours::quiet_text, "", "Name", "Points", "Length", "Settings", "Date");
    for (std::size_t i = 0; i < records.size(); ++i) {
        const bool latest = before_leaderboard_ == Page::result && place_ == i;
        row(origin.y + (11 + 2.6F * static_cast<float>(i)) * u, latest ? colours::head : colours::text,
            std::to_string(i + 1), records[i].name, std::to_string(records[i].points),
            std::to_string(records[i].length), records[i].settings, records[i].date);
    }
}

void Interface::draw_result(Canvas& canvas) const
{
    const float u = unit(), top = panel().y, middle = width_ / 2;
    const Ending ending = course_->ending();
    canvas.centred_text(middle, top + 3.5F * u, 5 * u, ending == Ending::full ? "You won" : "Game over", colours::title);
    canvas.centred_text(middle, top + 10.5F * u, 1.6F * u,
                        ending == Ending::wall   ? "The snake ran into the wall."
                        : ending == Ending::body ? "The snake bit its own body."
                                                 : "The snake fills the whole field.",
                        colours::text);
    canvas.centred_text(middle, top + 14.5F * u, 3 * u, std::to_string(course_->points()) + " points", colours::head);
    canvas.centred_text(middle, top + 19 * u, 1.6F * u, "Length " + std::to_string(course_->length()), colours::text);
    canvas.centred_text(middle, top + 22 * u, 1.6F * u,
                        course_->points() == 0 ? "Nothing eaten, nothing to remember"
                        : place_               ? "Rank " + std::to_string(*place_ + 1) + " of the best ten"
                                               : "Not among the best ten",
                        colours::text);
    if (!stored_)
        canvas.centred_text(middle, top + 24.6F * u, 1.2F * u, "The result could not be stored.", colours::warning);
}

void Interface::draw_game(Canvas& canvas) const
{
    const float u = unit(), size = 1.6F * u, line = 0.9F * u;
    const Rectangle area = field_area();
    const float edge = std::max(1.0F, 0.25F * u);
    canvas.rectangle({area.x - edge, area.y - edge, area.width + 2 * edge, area.height + 2 * edge},
                     course_->field().open_edges ? colours::open_edge : colours::deadly_edge);
    canvas.rectangle(area, colours::field);
    if (const std::optional<Cell> food = course_->food()) {
        const Rectangle cell = cell_area(*food);
        const float inset = cell.width * 0.1F;
        canvas.rectangle({cell.x + inset, cell.y + inset, cell.width - 2 * inset, cell.height - 2 * inset}, colours::food);
    }
    draw_snake(canvas);

    // The points come last: on a very low window they stay readable above everything else.
    canvas.text(1.5F * u, line, size, "Points " + std::to_string(course_->points()), colours::text);
    canvas.centred_text(width_ / 2, line, size, "Length " + std::to_string(course_->length()), colours::text);
    canvas.right_text(width_ - 1.5F * u, line, size,
                      "Best " + std::to_string(std::max(course_->points(), keeper_.leaderboard().best_points())),
                      colours::text);
    if (page_ == Page::game && waiting_)
        canvas.centred_text(width_ / 2, area.y + area.height * 0.3F, 1.8F * u, "Press an arrow key", colours::text);
}

void Interface::draw_snake(Canvas& canvas) const
{
    const std::deque<Cell>& body = course_->body();
    const float size = cell_area({0, 0}).width, inset = size * 0.08F;
    const auto corner = [&](Cell cell) {
        const Rectangle area = cell_area(cell);
        return Point{area.x, area.y};
    };
    const auto next_to_each_other = [](Cell a, Cell b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) == 1; };
    // One bar from cell to cell, so that neighbouring parts of the snake can be told apart.
    const auto bar = [&](Point a, Point b, Colour colour) {
        const float left = std::min(a.x, b.x) + inset, top = std::min(a.y, b.y) + inset;
        canvas.rectangle({left, top, std::max(a.x, b.x) + size - inset - left, std::max(a.y, b.y) + size - inset - top},
                         colour);
    };
    // Between two steps the head slides into its cell and the end of the tail out of the one it has left.
    const bool sliding = !waiting_ && course_->ending() == Ending::none && course_->steps() > 0;
    const float part = sliding ? static_cast<float>(std::min(1.0, pace_.progress())) : 1.0F;
    const auto slide = [&](Cell from, Cell to) {
        const Point a = corner(from), b = corner(to);
        return Point{between(a.x, b.x, part), between(a.y, b.y, part)};
    };

    for (std::size_t i = 1; i + 1 < body.size(); ++i) {
        if (next_to_each_other(body[i], body[i + 1]))
            bar(corner(body[i]), corner(body[i + 1]), colours::body);
        else
            bar(corner(body[i]), corner(body[i]), colours::body);
    }
    const Cell last = body.back();
    if (body.size() > 1)
        bar(corner(last), corner(last), colours::body);
    const std::optional<Cell> left = course_->left_behind();
    if (sliding && left && body.size() > 1 && next_to_each_other(*left, last))
        bar(slide(*left, last), corner(last), colours::body);

    Point head = corner(body.front());
    if (body.size() > 1 && next_to_each_other(body[1], body[0])) {
        head = slide(body[1], body[0]);
        bar(corner(body[1]), head, colours::body);
    }
    bar(head, head, colours::head);

    // Two eyes look where the snake goes.
    const float eye = size * 0.16F, middle = size / 2;
    const float forward = size * 0.18F, aside = size * 0.2F;
    const int turn = static_cast<int>(course_->direction());
    constexpr int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
    for (const int side : {-1, 1}) {
        const float x = head.x + middle + forward * static_cast<float>(dx[turn]) + aside * static_cast<float>(side * dy[turn]);
        const float y = head.y + middle + forward * static_cast<float>(dy[turn]) + aside * static_cast<float>(side * dx[turn]);
        canvas.rectangle({x - eye / 2, y - eye / 2, eye, eye}, colours::ground);
    }
}

} // namespace snake
