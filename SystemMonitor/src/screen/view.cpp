#include "screen/view.hpp"

#include <algorithm>
#include <climits>
#include <cmath>

#include "model/units.hpp"
#include "screen/table.hpp"
#include "term/text.hpp"

namespace screen {
namespace {

using term::Canvas;
using term::Color;
using term::Style;

struct Glyphs {
    const char* horizontal;
    const char* vertical;
    const char* top_left;
    const char* top_right;
    const char* bottom_left;
    const char* bottom_right;
    const char* left_joint;
    const char* right_joint;
    const char* mark;  // of a bar
    const char* more;  // behind a text that was cut
    const char* down;
    const char* up;
};
constexpr Glyphs line_glyphs{"─", "│", "┌", "┐", "└", "┘", "├", "┤", "█", "…", "▼", "▲"};
constexpr Glyphs ascii_glyphs{"-", "|", "+", "+", "+", "+", "+", "+", "#", "+", "v", "^"};

const Glyphs& glyphs_of(const State& state) { return state.ascii ? ascii_glyphs : line_glyphs; }

Style bold() {
    Style style;
    style.bold = true;
    return style;
}

Style reversed() {
    Style style;
    style.reverse = true;
    return style;
}

Style load_style(double percent) {
    Style style;
    style.color = percent >= 90 ? Color::red : percent >= 70 ? Color::orange : Color::green;
    return style;
}

std::string percent_with_sign(std::optional<double> percent) {
    return percent ? model::percent_text(percent) + "%" : model::unknown;
}

std::string or_unknown(const std::string& text) { return text.empty() ? model::unknown : text; }

// A text that was moved to the left by some columns. A mark in the first one shows that something is missing there. Half
// of a wide character becomes a space.
std::string moved_to_the_left(const std::string& text, int columns, const std::string& mark) {
    if (columns <= 0 || text.empty()) return text;
    const int hidden = columns + 1;  // the mark takes the place of one more
    term::UnitReader reader(text);
    int skipped = 0;
    while (const auto unit = reader.next()) {
        skipped += unit->width;
        if (skipped >= hidden) {
            return mark + std::string(static_cast<std::size_t>(skipped - hidden), ' ') + text.substr(unit->end);
        }
    }
    return mark;
}

// A label, a bar and its number: "CPU    [████      ]  52.5%"
void draw_bar(Canvas& canvas, const Glyphs& glyphs, int row, int column, int width, const std::string& label,
              int label_width, std::optional<double> percent, const std::string& detail, int detail_width) {
    constexpr int number_width = 7;  // " 100.0%"
    constexpr int least_bar = 4;
    canvas.write(row, column, term::shorten(label, label_width, glyphs.more), {}, label_width);
    int bar = width - label_width - 3 - number_width - (detail_width > 0 ? detail_width + 2 : 0);
    if (bar < least_bar && detail_width > 0) {
        bar += detail_width + 2;
        detail_width = 0;
    }
    int at = column + label_width + 1;
    if (bar >= 1) {
        canvas.write(row, at, "[");
        if (percent) canvas.fill(row, at + 1, marks_of(bar, *percent), glyphs.mark, load_style(*percent));
        canvas.write(row, at + 1 + bar, "]");
        at += bar + 2;
    }
    canvas.write(row, at, term::pad_left(percent_with_sign(percent), number_width), bold(), column + width - at);
    if (detail_width > 0) canvas.write(row, at + number_width + 2, detail, {}, detail_width);
}

void draw_line(Canvas& canvas, const Glyphs& glyphs, int row, const char* left, const char* right, const std::string& title,
               const std::string& right_title = {}) {
    const int columns = canvas.columns();
    canvas.fill(row, 0, columns, glyphs.horizontal);
    canvas.write(row, 0, left);
    canvas.write(row, columns - 1, right);
    const int room = columns - 6;
    const std::string shown = term::shorten(title, room, glyphs.more);
    if (!shown.empty()) canvas.write(row, 2, " " + shown + " ", bold());
    const int used = term::width_of(shown);
    const int right_width = term::width_of(right_title);
    if (right_width > 0 && used + right_width + 4 <= room) {
        canvas.write(row, columns - right_width - 4, " " + right_title + " ");
    }
}

std::string limits_text(const model::Snapshot& snapshot) {
    std::string text;
    if (snapshot.core_limit) text = model::cores_text(*snapshot.core_limit);
    if (snapshot.memory_limit) {
        if (!text.empty()) text += ", ";
        text += model::amount_text(snapshot.memory_limit_used, snapshot.memory_limit);
    }
    return text;
}

std::vector<std::pair<std::string, std::string>> values_of(const model::Snapshot& snapshot) {
    std::vector<std::pair<std::string, std::string>> values = {
        {"System", or_unknown(snapshot.system_name)},
        {"Kernel", or_unknown(snapshot.kernel)},
        {"Up", model::duration_text(snapshot.uptime)},
        {"Load", model::load_text(snapshot.load)},
        {"Tasks", std::to_string(snapshot.processes.size()) + " processes, " + std::to_string(snapshot.running) + " running"},
    };
    const std::string limits = limits_text(snapshot);
    if (!limits.empty()) values.emplace_back("Limits", limits);
    return values;
}

void draw_upper_part(Canvas& canvas, const State& state, const Layout& layout) {
    const Glyphs& glyphs = glyphs_of(state);
    const model::Snapshot& snapshot = state.snapshot;
    const int inner = canvas.columns() - 4;  // between the frame and one empty column on each side
    constexpr int label_width = 7;

    draw_line(canvas, glyphs, 0, glyphs.top_left, glyphs.top_right, or_unknown(snapshot.host));
    const auto values = values_of(snapshot);
    const int value_width = layout.pairs ? (inner - 2) / 2 : inner;
    for (std::size_t index = 0; index < values.size(); ++index) {
        const int position = static_cast<int>(index);
        const int row = 1 + (layout.pairs ? position / 2 : position);
        const int column = 2 + (layout.pairs && position % 2 == 1 ? value_width + 2 : 0);
        canvas.write(row, column, values[index].first);
        const int room = value_width - label_width - 1;
        canvas.write(row, column + label_width + 1, term::shorten(values[index].second, room, glyphs.more), bold(), room);
    }

    int row = 1 + layout.value_rows;
    const std::string cores = std::to_string(snapshot.cores.size()) + (snapshot.cores.size() == 1 ? " core" : " cores");
    const std::string memory = model::amount_text(snapshot.memory_used, snapshot.memory_total);
    const bool no_swap = snapshot.swap_total == std::uint64_t{0};
    const std::string swap = no_swap ? "none" : model::amount_text(snapshot.swap_used, snapshot.swap_total);
    const int detail_width =
        std::max({term::width_of(cores), term::width_of(memory), term::width_of(swap), term::width_of("1023M of 1023G")});

    draw_bar(canvas, glyphs, row++, 2, inner, "CPU", label_width, snapshot.cpu_percent, cores, detail_width);
    if (layout.core_rows > 0) {
        const int cell = (inner + 2) / layout.core_columns;
        const int places = layout.core_rows * layout.core_columns;
        const int count = static_cast<int>(snapshot.cores.size());
        int place = 0;
        for (const auto& [number, percent] : snapshot.cores) {
            const int core_row = row + place % layout.core_rows;
            const int column = 2 + place / layout.core_rows * cell;
            if (place == places - 1 && count > places) {
                canvas.write(core_row, column, "and " + std::to_string(count - place) + " more cores", {}, cell - 2);
                break;
            }
            draw_bar(canvas, glyphs, core_row, column, cell - 2, term::pad_left(std::to_string(number), 3), 3, percent, {}, 0);
            ++place;
        }
        row += layout.core_rows;
    }
    draw_bar(canvas, glyphs, row++, 2, inner, "Memory", label_width, model::share(snapshot.memory_used, snapshot.memory_total),
             memory, detail_width);
    draw_bar(canvas, glyphs, row++, 2, inner, "Swap", label_width,
             no_swap ? std::nullopt : model::share(snapshot.swap_used, snapshot.swap_total), swap, detail_width);

    std::string title = std::to_string(state.shown.size());
    if (state.shown.size() != snapshot.processes.size()) title += " of " + std::to_string(snapshot.processes.size());
    title += state.shown.size() == 1 && state.shown.size() == snapshot.processes.size() ? " process" : " processes";
    if (!state.user.empty()) title += " of user " + state.user;
    if (!state.filter.empty()) title += " with \"" + state.filter + "\"";
    char interval[32];
    std::snprintf(interval, sizeof interval, "every %g s", state.interval);
    draw_line(canvas, glyphs, row, glyphs.left_joint, glyphs.right_joint, title, interval);

    for (int line = 1; line < canvas.rows() - 2; ++line) {
        if (line == row) continue;
        canvas.write(line, 0, glyphs.vertical);
        canvas.write(line, canvas.columns() - 1, glyphs.vertical);
    }
    draw_line(canvas, glyphs, canvas.rows() - 2, glyphs.bottom_left, glyphs.bottom_right, {});
}

// The upper part for low terminals: as many values as fit into one line.
void draw_one_line(Canvas& canvas, const State& state) {
    const model::Snapshot& snapshot = state.snapshot;
    const std::string cpu = percent_with_sign(snapshot.cpu_percent);
    const std::string memory = percent_with_sign(model::share(snapshot.memory_used, snapshot.memory_total));
    std::vector<std::string> parts = {"CPU " + cpu, "MEM " + memory};
    if (term::width_of(parts[0]) + 1 + term::width_of(parts[1]) > canvas.columns()) parts = {"C " + cpu, "M " + memory};
    if (snapshot.swap_total && *snapshot.swap_total > 0) {
        parts.push_back("SWAP " + percent_with_sign(model::share(snapshot.swap_used, snapshot.swap_total)));
    }
    parts.push_back("LOAD " + model::load_text(snapshot.load));
    parts.push_back(std::to_string(snapshot.processes.size()) + " tasks, " + std::to_string(snapshot.running) + " running");
    parts.push_back("UP " + model::duration_text(snapshot.uptime));
    parts.push_back(or_unknown(snapshot.host));
    parts.push_back(or_unknown(snapshot.system_name));

    int column = 0;
    for (const std::string& part : parts) {
        const int start = column == 0 ? 0 : column + (canvas.columns() < 40 ? 1 : 2);
        if (start + term::width_of(part) > canvas.columns()) break;
        column = canvas.write(0, start, part, bold());
    }
}

void draw_table(Canvas& canvas, const State& state, const Layout& layout) {
    const Glyphs& glyphs = glyphs_of(state);
    const int left = layout.compact ? 0 : 2;
    const int width = canvas.columns() - 2 * left;
    const auto columns = choose_columns(state.snapshot, state.shown, state.order, width);

    for (const TableColumn& column : columns) {
        std::string title = title_of(column.field);
        if (is_sorted_by(column.field, state.order.column)) {
            const std::string arrow = model::is_ascending(state.order) ? glyphs.up : glyphs.down;
            title = is_right_aligned(column.field) ? arrow + title : title + arrow;
        }
        if (is_right_aligned(column.field)) title = term::pad_left(title, column.width);
        canvas.write(layout.table_row, left + column.start, title, bold(), column.width);
    }

    for (int line = 0; line < layout.process_rows; ++line) {
        const std::size_t index = state.top + static_cast<std::size_t>(line);
        if (index >= state.shown.size()) break;
        const model::Process& process = state.snapshot.processes[state.shown[index]];
        const int row = layout.table_row + 1 + line;
        for (const TableColumn& column : columns) {
            std::string text = text_of(column.field, process);
            if (column.field == Field::command) text = moved_to_the_left(text, state.shift, glyphs.more);
            text = term::shorten(text, column.width, glyphs.more);
            if (is_right_aligned(column.field)) text = term::pad_left(text, column.width);
            Style style;
            if (column.field == Field::state && process.state == 'R') style.color = Color::green;
            if (column.field == Field::state && (process.state == 'Z' || process.state == 'D')) style.color = Color::red;
            canvas.write(row, left + column.start, text, style, column.width);
        }
        if (state.selected == index) canvas.restyle(row, left, width, reversed());
    }
    if (state.shown.empty() && layout.process_rows > 0) {
        canvas.write(layout.table_row + 1, left, "no process to show", {}, width);
    }
}

void draw_last_line(Canvas& canvas, const State& state) {
    const Glyphs& glyphs = glyphs_of(state);
    const int row = canvas.rows() - 1;
    int column = 0;
    if (state.paused) {
        Style style = bold();
        style.reverse = true;
        column = canvas.write(row, 0, "PAUSED", style) + 1;
    }
    const int room = canvas.columns() - column;

    if (state.mode == Mode::filter) {
        const std::string prompt = room >= 30 ? "Filter: " : "/";
        column = canvas.write(row, column, prompt, bold());
        const auto view = state.filter_line.view(canvas.columns() - column, glyphs.more);
        canvas.write(row, column, view.shown);
        canvas.cursor = term::Position{row, std::min(column + view.cursor_column, canvas.columns() - 1)};
        return;
    }
    if (!state.message.empty()) {
        canvas.write(row, column, term::shorten(state.message, room, glyphs.more), bold(), room);
        return;
    }
    const std::pair<const char*, const char*> keys[] = {{"q", "end"},   {"h", "help"},   {"/", "filter"}, {"cmtapu", "sort"},
                                                        {"x", "signal"}, {"Space", state.paused ? "continue" : "pause"}, {"1", "cores"}, {"+-", "speed"}};
    for (const auto& [key, meaning] : keys) {
        const int needed = term::width_of(key) + 1 + term::width_of(meaning);
        if (column + needed > canvas.columns()) break;
        column = canvas.write(row, column, key, bold());
        column = canvas.write(row, column, std::string(" ") + meaning) + 2;
    }
}

// Lines above the picture: in a frame, or over the whole width where there is no space for one.
void draw_panel(Canvas& canvas, const State& state, const Layout& layout, const std::string& title,
                const std::vector<std::string>& lines, std::size_t top) {
    const Glyphs& glyphs = glyphs_of(state);
    const int count = static_cast<int>(lines.size());
    int longest = term::width_of(title) + 2;
    for (const std::string& line : lines) longest = std::max(longest, term::width_of(line));

    const bool framed = !layout.compact && canvas.rows() >= 8;
    const int border = framed ? 2 : 0;
    const int width = std::min(framed ? longest + 4 : canvas.columns(), canvas.columns());
    const int height = std::min(count + border, canvas.rows() - (framed ? 2 : 0));
    const int first_row = framed ? (canvas.rows() - height) / 2 : canvas.rows() - height;
    const int first_column = (canvas.columns() - width) / 2;
    const int text_column = first_column + border;
    const int text_width = width - 2 * border;

    for (int row = first_row; row < first_row + height; ++row) canvas.fill(row, first_column, width, " ");
    if (framed) {
        const int last_row = first_row + height - 1;
        const int last_column = first_column + width - 1;
        for (int row = first_row; row <= last_row; ++row) {
            canvas.write(row, first_column, glyphs.vertical);
            canvas.write(row, last_column, glyphs.vertical);
        }
        for (const int row : {first_row, last_row}) canvas.fill(row, first_column, width, glyphs.horizontal);
        canvas.write(first_row, first_column, glyphs.top_left);
        canvas.write(first_row, last_column, glyphs.top_right);
        canvas.write(last_row, first_column, glyphs.bottom_left);
        canvas.write(last_row, last_column, glyphs.bottom_right);
        canvas.write(first_row, first_column + 2, " " + term::shorten(title, width - 6, glyphs.more) + " ", bold());
    }
    const int text_rows = height - border;
    for (int line = 0; line < text_rows; ++line) {
        const std::size_t index = top + static_cast<std::size_t>(line);
        if (index >= lines.size()) break;
        canvas.write(first_row + border / 2 + line, text_column, term::shorten(lines[index], text_width, glyphs.more),
                     framed ? Style{} : bold(), text_width);
    }
}

std::vector<std::string> question_lines(const State& state, int columns) {
    const model::Process& process = *state.asked_about;
    const char* more = glyphs_of(state).more;
    return {"Send a signal to",
            text_of(Field::number, process) + " of " + term::shorten(text_of(Field::user, process), 20, more),
            term::shorten(process.command, std::min(columns, 60), more), "[y]TERM [k]KILL [N]o"};
}

}  // namespace

const std::vector<std::string>& help_lines() {
    static const std::vector<std::string> lines = {
        "q Esc Ctrl-C     end",
        "Up Down k j      select a process",
        "PageUp PageDown  a page up or down",
        "Home End         first or last process",
        "Left Right       move long commands",
        "c m t a p u      sort by CPU, memory, time,",
        "                 age, number, user; again:",
        "                 the other way round",
        "/                filter; Enter keeps it,",
        "                 Esc removes it",
        "1                one bar per core",
        "+ -              shorter, longer interval",
        "Space            stop and continue",
        "x                send a signal",
        "h ?              this help; any other key",
        "                 closes it",
        "",
        "Up on the first process gives the",
        "selection up: the top stays in sight.",
    };
    return lines;
}

int marks_of(int width, double percent) {
    return static_cast<int>(std::lround(width * std::clamp(percent, 0.0, 100.0) / 100));
}

Layout lay_out(const State& state, int rows, int columns) {
    Layout layout;
    layout.too_small = rows < least_rows || columns < least_columns;
    if (layout.too_small) return layout;

    constexpr int least_processes = 4;
    layout.pairs = columns >= 66;
    const int values = static_cast<int>(values_of(state.snapshot).size());
    layout.value_rows = layout.pairs ? (values + 1) / 2 : values;
    // Two lines of the frame, one between the parts, three bars, the names of the columns and the last line.
    const int fixed = layout.value_rows + 8;
    layout.compact = columns < 30 || rows < fixed + least_processes;
    if (layout.compact) {
        layout.value_rows = 0;
        layout.table_row = 1;
        layout.process_rows = rows - 3;
        return layout;
    }

    const int cores = static_cast<int>(state.snapshot.cores.size());
    if (state.per_core && cores > 0) {
        constexpr int least_cell = 19;  // number, brackets, four marks, percent and a gap
        const int most_columns = std::max((columns - 2) / least_cell, 1);
        const int most_rows = std::max(std::min(rows - fixed - least_processes, rows / 2), 0);
        const int comfortable = std::clamp((columns - 2) / 38, 1, most_columns);
        layout.core_columns = std::clamp(most_rows > 0 ? (cores + most_rows - 1) / most_rows : 1, comfortable, most_columns);
        layout.core_rows = std::min((cores + layout.core_columns - 1) / layout.core_columns, most_rows);
    }
    layout.table_row = 1 + layout.value_rows + 3 + layout.core_rows + 1;
    layout.process_rows = rows - fixed - layout.core_rows;
    return layout;
}

Canvas draw(const State& state, int rows, int columns) {
    Canvas canvas(rows, columns);
    const Layout layout = lay_out(state, rows, columns);
    if (layout.too_small) {
        canvas.write(0, 0, "Too small: 20x5 is needed");
        return canvas;
    }
    if (layout.compact) {
        draw_one_line(canvas, state);
    } else {
        draw_upper_part(canvas, state, layout);
    }
    draw_table(canvas, state, layout);
    draw_last_line(canvas, state);
    if (state.mode == Mode::help) draw_panel(canvas, state, layout, "Keys", help_lines(), state.help_top);
    if (state.mode == Mode::question && state.asked_about) {
        draw_panel(canvas, state, layout, "Signal", question_lines(state, columns), 0);
    }
    return canvas;
}

}  // namespace screen
