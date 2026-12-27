#pragma once

#include "drawing.h"
#include "keeper.h"
#include "rules.h"
#include "settings.h"

#include <optional>
#include <string>
#include <vector>

namespace snake {

enum class Key { up, down, left, right, confirm, space, pause, back, other };

enum class Sound { move, choose, eat, crash, win };

/// The colours of the program. Tests compare pixels of the window with them.
namespace colours {
constexpr Colour ground{14, 16, 20};
constexpr Colour field{24, 27, 33};
constexpr Colour deadly_edge{170, 176, 190};
constexpr Colour open_edge{62, 68, 82};
constexpr Colour head{250, 220, 80};
constexpr Colour body{70, 180, 90};
constexpr Colour food{230, 60, 50};
constexpr Colour text{225, 228, 235};
constexpr Colour quiet_text{140, 146, 160};
constexpr Colour title{110, 205, 125};
constexpr Colour warning{255, 170, 80};
constexpr Colour entry{38, 43, 54};
constexpr Colour selected_entry{36, 98, 62};
constexpr Colour veil{8, 9, 12, 205};
} // namespace colours

/// Everything that the player sees and does, without any window: it takes keys, the mouse and passing time, and draws
/// shapes. This makes the whole program testable without a display.
class Interface {
public:
    enum class Page { main_menu, game, paused, game_menu, result, leaderboard, settings };

    struct Start {
        std::uint64_t seed = 0;
        std::string name = "player";
        std::optional<int> steps_per_second;
        std::optional<Field> field;
        bool open_edges = false; ///< --wrap: open edges, whatever the settings say
        bool mute = false;       ///< --mute: no sound, whatever the settings say
    };

    Interface(Start start, Keeper& keeper);

    void resize(float width, float height);
    void press(Key key);
    void point(float x, float y);
    void click(float x, float y);
    void lose_focus();
    /// Lets time pass, in seconds.
    void pass(double seconds);

    void draw(Canvas& canvas) const;

    /// True while the picture changes without the player doing anything.
    bool moves() const;
    bool ended() const { return ended_; }
    bool sound_wanted() const { return settings_.chosen.sound; }
    std::vector<Sound> take_sounds();

    Page page() const { return page_; }
    /// The entries of the page, as they are shown.
    std::vector<std::string> entries() const;
    std::size_t selected() const { return selected_; }
    Rectangle entry_area(std::size_t index) const;
    const std::optional<Course>& course() const { return course_; }
    /// Where a cell of the field is drawn.
    Rectangle cell_area(Cell cell) const;
    const GameSettings& settings() const { return settings_; }

private:
    enum class Choice {
        new_game, leaderboard, settings, exit, resume, restart, main_menu, play_again, speed, edges, size, sound, back
    };

    /// For this long (seconds) after the end of a game no key is taken: they were meant for the snake.
    static constexpr double rest_after_end = 0.5;

    std::vector<Choice> choices() const;
    std::string label(Choice choice) const;
    void open(Page page);
    void choose(Choice choice, int change);
    void change_setting(Choice choice, int change);
    void begin_game();
    void finish_game();

    float unit() const;
    Point panel() const;
    Rectangle field_area() const;
    void draw_entries(Canvas& canvas) const;
    void draw_game(Canvas& canvas) const;
    void draw_snake(Canvas& canvas) const;
    void draw_main_menu(Canvas& canvas) const;
    void draw_leaderboard(Canvas& canvas) const;
    void draw_result(Canvas& canvas) const;

    Start start_;
    Keeper& keeper_;
    GameSettings settings_;
    Page page_ = Page::main_menu;
    Page before_leaderboard_ = Page::main_menu;
    std::size_t selected_ = 0;
    float width_ = 800;
    float height_ = 800;

    std::optional<Course> course_;
    Pace pace_;
    bool waiting_ = false; // the snake lies still until the first turn
    std::uint64_t games_ = 0;
    double rest_ = 0;

    std::optional<std::size_t> place_; // of the last result
    bool stored_ = true;

    std::vector<Sound> sounds_;
    bool ended_ = false;
};

} // namespace snake
