#include "screen/monitor.hpp"

#include <signal.h>

#include <algorithm>
#include <iterator>
#include <cstdio>

#include "term/text.hpp"

namespace screen {

using term::Key;

Monitor::Monitor(const Settings& settings) : selection_(settings.selection), can_signal_(settings.can_signal) {
    state_.order = settings.order;
    state_.filter = settings.selection.text;
    state_.user = settings.user;
    state_.interval = settings.interval;
    state_.per_core = settings.per_core;
    state_.ascii = settings.ascii;
}

const model::Process* Monitor::selected() const {
    return state_.selected ? &state_.snapshot.processes[state_.shown[*state_.selected]] : nullptr;
}

void Monitor::update(model::Snapshot snapshot) {
    state_.snapshot = std::move(snapshot);
    rearrange();
}

void Monitor::resize(int rows, int columns) {
    rows_ = rows;
    columns_ = columns;
    // Nobody can answer a question that is not visible.
    if (state_.mode == Mode::question && lay_out(state_, rows, columns).too_small) state_.mode = Mode::browse;
    state_.help_top = std::min(state_.help_top, last_help_top());
    keep_selection_visible();
}

// Computes the lines of the table anew and finds the followed process in them.
void Monitor::rearrange() {
    state_.shown = model::arrange(state_.snapshot, state_.order, selection_);
    if (followed_) {
        const auto line = std::find_if(state_.shown.begin(), state_.shown.end(), [&](std::size_t position) {
            return state_.snapshot.processes[position].identity == *followed_;
        });
        if (line != state_.shown.end()) {
            state_.selected = static_cast<std::size_t>(line - state_.shown.begin());
        } else if (state_.shown.empty()) {
            state_.selected.reset();
            followed_.reset();
        } else {
            move_to(std::min(state_.selected.value_or(0), state_.shown.size() - 1));
        }
    }
    keep_selection_visible();
}

std::size_t Monitor::page() const {
    return static_cast<std::size_t>(std::max(lay_out(state_, rows_, columns_).process_rows, 1));
}

void Monitor::keep_selection_visible() {
    const std::size_t visible = page();
    const std::size_t count = state_.shown.size();
    if (state_.selected) {
        state_.top = std::min(state_.top, *state_.selected);
        if (*state_.selected >= state_.top + visible) state_.top = *state_.selected + 1 - visible;
    }
    state_.top = std::min(state_.top, count > visible ? count - visible : 0);
}

void Monitor::move_to(std::size_t line) {
    if (line >= state_.shown.size()) return;
    state_.selected = line;
    followed_ = selected()->identity;
    keep_selection_visible();
}

void Monitor::move_by(long lines) {
    if (state_.shown.empty()) return;
    const long last = static_cast<long>(state_.shown.size()) - 1;
    if (!state_.selected) {
        if (lines > 0) move_to(0);
        return;
    }
    const long now = static_cast<long>(*state_.selected);
    if (now == 0 && lines < 0) {
        // Without a selection the table shows its top again, whatever process is there.
        state_.selected.reset();
        followed_.reset();
        state_.top = 0;
        return;
    }
    move_to(static_cast<std::size_t>(std::clamp(now + lines, 0L, last)));
}

void Monitor::move_commands(int columns) {
    int longest = 0;
    for (const std::size_t position : state_.shown) {
        longest = std::max(longest, term::width_of(state_.snapshot.processes[position].command));
    }
    state_.shift = std::clamp(state_.shift + columns, 0, std::max(longest - 1, 0));
}

void Monitor::set_filter(const std::string& text) {
    selection_.text = text;
    state_.filter = text;
    rearrange();
}

void Monitor::sort_by(model::Column column) {
    if (state_.order.column == column) {
        state_.order.reversed = !state_.order.reversed;
    } else {
        state_.order = {column, false};
    }
    rearrange();
}

void Monitor::change_interval(int steps) {
    static constexpr double ladder[] = {0.1, 0.2, 0.5, 1, 2, 5, 10, 30, 60, 300, 900, 3600};
    constexpr int count = static_cast<int>(std::size(ladder));
    int at;
    if (steps < 0) {
        at = static_cast<int>(std::lower_bound(ladder, ladder + count, state_.interval) - ladder) - 1;
    } else {
        at = static_cast<int>(std::upper_bound(ladder, ladder + count, state_.interval) - ladder);
    }
    state_.interval = ladder[std::clamp(at, 0, count - 1)];
    char text[48];
    std::snprintf(text, sizeof text, "a new picture every %g s", state_.interval);
    show_message(text);
}

void Monitor::ask_for_signal() {
    const model::Process* process = selected();
    if (!can_signal_) {
        show_message("this is a saved state, signals are not possible");
    } else if (!process) {
        show_message("select a process with Up and Down first");
    } else {
        state_.asked_about = *process;
        state_.mode = Mode::question;
    }
}

Request Monitor::press(const Key& key) {
    state_.message.clear();
    if (key.is_control('c')) return {Request::Kind::end, 0, {}};
    switch (state_.mode) {
        case Mode::browse: return browse(key);
        case Mode::question: return answer(key);
        case Mode::filter: type_filter(key); break;
        case Mode::help: scroll_help(key); break;
    }
    return {};
}

Request Monitor::answer(const Key& key) {
    const model::Identity target = state_.asked_about->identity;
    state_.mode = Mode::browse;
    state_.asked_about.reset();
    if (key.is('y') || key.is('Y')) return {Request::Kind::signal, SIGTERM, target};
    if (key.is('k') || key.is('K')) return {Request::Kind::signal, SIGKILL, target};
    show_message("no signal was sent");
    return {};
}

void Monitor::type_filter(const Key& key) {
    switch (key.name) {
        case Key::Name::enter: state_.mode = Mode::browse; return;
        case Key::Name::escape:
            state_.mode = Mode::browse;
            set_filter({});
            return;
        case Key::Name::up: move_by(-1); return;
        case Key::Name::down: move_by(1); return;
        default: break;
    }
    if (state_.filter_line.handle(key)) set_filter(state_.filter_line.text());
}

std::size_t Monitor::help_page() const {
    const bool framed = !lay_out(state_, rows_, columns_).compact;
    return static_cast<std::size_t>(std::max(framed ? rows_ - 4 : rows_, 1));
}

std::size_t Monitor::last_help_top() const {
    const std::size_t lines = help_lines().size();
    return lines - std::min(lines, help_page());
}

void Monitor::scroll_help(const Key& key) {
    const std::size_t visible = help_page();
    const std::size_t last = last_help_top();
    if (key.name == Key::Name::down || key.is('j')) {
        state_.help_top = std::min(state_.help_top + 1, last);
    } else if (key.name == Key::Name::up || key.is('k')) {
        state_.help_top -= std::min<std::size_t>(state_.help_top, 1);
    } else if (key.name == Key::Name::page_down) {
        state_.help_top = std::min(state_.help_top + visible, last);
    } else if (key.name == Key::Name::page_up) {
        state_.help_top -= std::min(state_.help_top, visible);
    } else {
        state_.mode = Mode::browse;
    }
}

Request Monitor::browse(const Key& key) {
    const long page_lines = static_cast<long>(page());
    switch (key.name) {
        case Key::Name::escape: return {Request::Kind::end, 0, {}};
        case Key::Name::up: move_by(-1); return {};
        case Key::Name::down: move_by(1); return {};
        case Key::Name::page_up: move_by(-page_lines); return {};
        case Key::Name::page_down: move_by(page_lines); return {};
        case Key::Name::home: move_to(0); return {};
        case Key::Name::end:
            if (!state_.shown.empty()) move_to(state_.shown.size() - 1);
            return {};
        case Key::Name::left: move_commands(-8); return {};
        case Key::Name::right: move_commands(8); return {};
        case Key::Name::character: break;
        default: return {};
    }
    if (key.text.size() != 1) return {};
    switch (key.text[0]) {
        case 'q': return {Request::Kind::end, 0, {}};
        case 'k': move_by(-1); break;
        case 'j': move_by(1); break;
        case 'c': sort_by(model::Column::cpu); break;
        case 'm': sort_by(model::Column::memory); break;
        case 't': sort_by(model::Column::time); break;
        case 'a': sort_by(model::Column::age); break;
        case 'p': sort_by(model::Column::number); break;
        case 'u': sort_by(model::Column::user); break;
        case '/':
            state_.mode = Mode::filter;
            state_.filter_line.replace(state_.filter);
            break;
        case '1':
            state_.per_core = !state_.per_core;
            keep_selection_visible();
            break;
        case '+': change_interval(-1); return {Request::Kind::change_interval, 0, {}};
        case '-': change_interval(1); return {Request::Kind::change_interval, 0, {}};
        case ' ':
            state_.paused = !state_.paused;
            return {state_.paused ? Request::Kind::nothing : Request::Kind::renew, 0, {}};
        case 'x': ask_for_signal(); break;
        case 'h':
        case '?':
            state_.mode = Mode::help;
            state_.help_top = 0;
            break;
        default: break;
    }
    return {};
}

}  // namespace screen
