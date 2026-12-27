// The behaviour of the full-screen monitor: what keys, new values and a new size do to the state. Knows no terminal.
#pragma once

#include <optional>

#include "screen/view.hpp"
#include "term/keys.hpp"

namespace screen {

struct Settings {
    model::Order order;
    model::Selection selection;
    std::string user;            // the user as given on the command line, for the title
    double interval = 1;
    bool per_core = false;
    bool ascii = false;
    bool can_signal = true;      // false for a saved state
};

// What the surrounding program has to do after a key.
struct Request {
    enum class Kind { nothing, end, renew, change_interval, signal };
    Kind kind = Kind::nothing;
    int signal = 0;
    model::Identity target;
};

class Monitor {
public:
    explicit Monitor(const Settings& settings);

    void update(model::Snapshot snapshot);
    void resize(int rows, int columns);
    Request press(const term::Key& key);
    void show_message(std::string message) { state_.message = std::move(message); }

    const State& state() const { return state_; }
    // The selected process, if there is one.
    const model::Process* selected() const;
    term::Canvas draw() const { return screen::draw(state_, rows_, columns_); }

private:
    Request browse(const term::Key& key);
    Request answer(const term::Key& key);
    void type_filter(const term::Key& key);
    void scroll_help(const term::Key& key);

    void set_filter(const std::string& text);
    void sort_by(model::Column column);
    void change_interval(int steps);
    void ask_for_signal();
    void move_by(long lines);
    void move_to(std::size_t line);
    void move_commands(int columns);
    void rearrange();
    void keep_selection_visible();
    std::size_t page() const;
    std::size_t help_page() const;
    std::size_t last_help_top() const;

    State state_;
    model::Selection selection_;
    bool can_signal_;
    std::optional<model::Identity> followed_;
    int rows_ = 24;
    int columns_ = 80;
};

}  // namespace screen
