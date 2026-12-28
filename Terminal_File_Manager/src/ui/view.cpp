#include "ui/view.hpp"

#include <grp.h>
#include <pwd.h>
#include <sys/sysmacros.h>

#include <algorithm>
#include <functional>
#include <map>
#include <string_view>

#include "term/text.hpp"

namespace ui {
namespace {

using files::Entry;
using files::Kind;
using files::Preview;
using term::Canvas;
using term::Color;
using term::Style;

constexpr std::string_view cut = "…";

// For messages and questions, which begin with the action and end with the reason or the consequence. If there is no room
// for everything, the middle is left out: usually a part of a long name.
std::string shorten_middle(const std::string& text, int columns) {
    const int room = columns - term::width_of(cut);
    if (term::width_of(text) <= columns || room < 10) return term::shorten(text, columns, cut);
    int width = term::width_of(text);
    std::size_t begin = 0;
    term::UnitReader reader(text);
    while (width > room * 3 / 5) {
        const auto unit = reader.next();
        if (!unit) break;
        width -= unit->width;
        begin = unit->end;
    }
    return term::clip(text, room - width) + std::string(cut) + term::visible(std::string_view(text).substr(begin));
}

Style plain(Color color) {
    Style style;
    style.color = color;
    return style;
}
Style bold(Color color = Color::standard) {
    Style style = plain(color);
    style.bold = true;
    return style;
}
Style dim() {
    Style style;
    style.dim = true;
    return style;
}

Style style_of(const Entry& entry) {
    switch (entry.kind) {
        case Kind::directory: return bold(Color::cyan);
        case Kind::link: return entry.target_kind ? plain(Color::cyan) : plain(Color::red);
        case Kind::pipe:
        case Kind::socket:
        case Kind::device: return plain(Color::yellow);
        case Kind::unknown: return plain(Color::red);
        case Kind::file: return entry.is_executable() ? plain(Color::green) : Style{};
    }
    return {};
}

// A part of the picture that is one column of the file manager.
struct Column {
    int left = 0;
    int width = 0;
    int top = 0;
    int height = 0;
};

void write_note(Canvas& canvas, const Column& column, const std::string& text, Style style) {
    if (column.height > 0) canvas.write(column.top, column.left, " " + term::shorten(text, column.width - 1, cut), style, column.width);
}

void write_entry(Canvas& canvas, const Column& column, int line, const Entry& entry, bool marked, Style style) {
    const std::string sign = files::sign_of(entry);
    const int name_width = column.width - 1 - term::width_of(sign);
    const std::string name = name_width > 0 ? term::shorten_name(entry.name, name_width, cut) : std::string();
    const int row = column.top + line;
    if (style.reverse) canvas.fill(row, column.left, column.width, " ", style);
    canvas.write(row, column.left, marked ? "+" : " ", style, column.width);
    canvas.write(row, column.left + 1, name + sign, style, column.width - 1);
}

std::string reason(int error) { return files::Failure{{}, error, {}}.reason(); }

void draw_parent(Canvas& canvas, const Column& column, const State& state) {
    const model::Browser& browser = state.browser;
    if (browser.here().path == "/") return;
    if (browser.parent_error() != 0) return write_note(canvas, column, reason(browser.parent_error()), plain(Color::red));
    const std::string current = files::name_of(browser.here().path);
    // The current directory is shown even if it is hidden.
    std::vector<const Entry*> shown;
    std::size_t position = 0;
    for (const Entry& entry : browser.parent_entries()) {
        const bool is_current = entry.name == current;
        if (is_current) position = shown.size();
        if (is_current || browser.shows_hidden() || !entry.is_hidden()) shown.push_back(&entry);
    }
    const auto height = static_cast<std::size_t>(column.height);
    std::size_t top = position > height / 2 ? position - height / 2 : 0;
    if (top + height > shown.size()) top = shown.size() > height ? shown.size() - height : 0;
    for (std::size_t line = 0; line < height && top + line < shown.size(); ++line) {
        const Entry& entry = *shown[top + line];
        Style style = style_of(entry);
        if (entry.name == current) style.underline = true;
        write_entry(canvas, column, static_cast<int>(line), entry, false, style);
    }
}

void draw_current(Canvas& canvas, const Column& column, const State& state) {
    const model::Browser& browser = state.browser;
    if (browser.count() == 0) {
        if (browser.error() != 0) return write_note(canvas, column, reason(browser.error()), plain(Color::red));
        const bool really = browser.total_count() == 0;
        return write_note(canvas, column, really ? "(empty)" : browser.filter().empty() ? "(only hidden entries)" : "(no match)", dim());
    }
    for (int line = 0; line < column.height; ++line) {
        const std::size_t index = browser.top() + static_cast<std::size_t>(line);
        if (index >= browser.count()) break;
        const Entry& entry = browser.entry(index);
        Style style = style_of(entry);
        const bool marked = browser.is_marked(entry.name);
        if (marked) style.bold = true;
        if (index == browser.position()) style.reverse = true;
        write_entry(canvas, column, line, entry, marked, style);
    }
}

// Tabs reach up to the next multiple of eight columns, so they cannot be replaced one by one.
std::string expand_tabs(const std::string& line, int columns) {
    if (line.find('\t') == std::string::npos) return line;
    std::string expanded;
    int column = 0;
    term::UnitReader reader(line);
    while (const auto unit = reader.next()) {
        const std::string_view original = std::string_view(line).substr(unit->begin, unit->end - unit->begin);
        if (original == "\t") {
            const int spaces = 8 - column % 8;
            expanded.append(static_cast<std::size_t>(spaces), ' ');
            column += spaces;
        } else {
            expanded += original;
            column += unit->width;
        }
        if (column > columns) break;
    }
    return expanded;
}

void draw_bytes(Canvas& canvas, const Column& column, const std::string& bytes) {
    // 6 columns for the position, and for each byte 3 in hexadecimal and 1 as a character.
    const int room = (column.width - 8) / 4;
    const std::size_t per_line = room >= 16 ? 16 : room >= 8 ? 8 : room >= 4 ? 4 : 1;
    char buffer[32];
    for (int line = 0; line < column.height; ++line) {
        const std::size_t begin = static_cast<std::size_t>(line) * per_line;
        if (begin >= bytes.size()) break;
        std::snprintf(buffer, sizeof buffer, " %06zx", begin);
        std::string text = buffer;
        std::string characters;
        for (std::size_t at = begin; at < begin + per_line; ++at) {
            if (at >= bytes.size()) {
                text += "   ";
                continue;
            }
            const auto byte = static_cast<unsigned char>(bytes[at]);
            std::snprintf(buffer, sizeof buffer, " %02x", byte);
            text += buffer;
            characters += byte >= 0x20 && byte < 0x7f ? static_cast<char>(byte) : '.';
        }
        canvas.write(column.top + line, column.left, text + " " + characters, {}, column.width);
    }
}

void draw_preview(Canvas& canvas, Column column, const State& state) {
    const Preview& preview = state.preview;
    if (state.browser.count() == 0) return;
    if (!preview.link_target.empty() && column.height > 0) {
        write_note(canvas, column, "-> " + preview.link_target, dim());
        ++column.top;
        --column.height;
    }
    const auto height = static_cast<std::size_t>(std::max(column.height, 0));
    switch (preview.kind) {
        case Preview::Kind::nothing: return;
        case Preview::Kind::loading: return write_note(canvas, column, "(loading)", dim());
        case Preview::Kind::problem: return write_note(canvas, column, preview.text, plain(Color::red));
        case Preview::Kind::special: return write_note(canvas, column, "(" + preview.text + ")", dim());
        case Preview::Kind::directory:
            if (preview.entry_count == 0) return write_note(canvas, column, "(empty)", dim());
            for (std::size_t line = 0; line < std::min(height, preview.entries.size()); ++line) {
                const Entry& entry = preview.entries[line];
                write_entry(canvas, column, static_cast<int>(line), entry, false, style_of(entry));
            }
            return;
        case Preview::Kind::text:
            if (preview.lines.empty()) return write_note(canvas, column, "(empty)", dim());
            for (std::size_t line = 0; line < std::min(height, preview.lines.size()); ++line) {
                const int width = column.width - 1;
                canvas.write(column.top + static_cast<int>(line), column.left + 1,
                             term::shorten(expand_tabs(preview.lines[line], width), width, cut), {}, width);
            }
            return;
        case Preview::Kind::binary: {
            write_note(canvas, column, "binary file, " + files::size_text(preview.size), dim());
            Column rest = column;
            ++rest.top;
            --rest.height;
            return draw_bytes(canvas, rest, preview.bytes);
        }
    }
}

// Names of users and groups. Looked up once, because this may ask a server.
std::string user_name(uid_t user) {
    static std::map<uid_t, std::string> known;
    const auto [place, is_new] = known.try_emplace(user);
    if (is_new) {
        const passwd* entry = getpwuid(user);
        place->second = entry ? entry->pw_name : std::to_string(user);
    }
    return place->second;
}
std::string group_name(gid_t id) {
    static std::map<gid_t, std::string> known;
    const auto [place, is_new] = known.try_emplace(id);
    if (is_new) {
        const group* entry = getgrgid(id);
        place->second = entry ? entry->gr_name : std::to_string(id);
    }
    return place->second;
}

std::string details(const State& state) {
    const Entry* entry = state.browser.selected();
    if (!entry) return {};
    if (entry->kind == Kind::unknown) return "?????????? " + reason(entry->error);
    std::string text = files::permissions_text(*entry) + " " + user_name(entry->user) + " " + group_name(entry->group) + " ";
    if (entry->kind == Kind::link) {
        return text + "-> " + entry->target + (entry->is_broken_link() ? " (" + files::target_problem(*entry) + ")" : "");
    }
    text += state.exact_sizes ? std::to_string(entry->size) : files::size_text(entry->size);
    return text + " " + files::time_text(entry->changed);
}

void draw_header(Canvas& canvas, const State& state) {
    const model::Browser& browser = state.browser;
    const int columns = canvas.columns();
    // The most important part first; what does not fit is left out from the end.
    std::vector<std::pair<std::string, Style>> parts;
    const std::size_t position = browser.count() == 0 ? 0 : browser.position() + 1;
    parts.push_back({std::to_string(position) + "/" + std::to_string(browser.count()), {}});
    if (state.settings.is_root) parts.push_back({"[root]", bold(Color::red)});
    if (state.settings.read_only) parts.push_back({"[read-only]", bold(Color::yellow)});
    if (browser.mark_count() > 0) parts.push_back({std::to_string(browser.mark_count()) + " marked", bold()});
    if (!browser.filter().empty()) parts.push_back({"filter: " + term::shorten(browser.filter(), 20, cut), bold()});

    const int least_path = std::min(12, columns / 2);
    int used = 0;
    std::size_t count = 0;
    while (count < parts.size()) {
        const int more = term::width_of(parts[count].first) + 2;
        if (used + more > columns - least_path) break;
        used += more;
        ++count;
    }
    std::string path = files::with_tilde(browser.here().path, state.settings.home);
    // The end of the path says more than its beginning.
    const int room = columns - used;
    if (term::width_of(path) > room) {
        std::size_t begin = 0;
        const std::string whole = path;
        term::UnitReader reader(whole);
        while (term::width_of(std::string_view(whole).substr(begin)) > room - 1) {
            const auto unit = reader.next();
            if (!unit) break;
            begin = unit->end;
        }
        path = std::string(cut) + whole.substr(begin);
    }
    const int after = canvas.write(0, 0, path, bold(), room);
    int column = after;
    for (std::size_t index = 0; index < count; ++index) {
        column = canvas.write(0, column + 2, parts[index].first, parts[index].second);
    }
}

void draw_last_line(Canvas& canvas, const State& state) {
    const int row = canvas.rows() - 1;
    const int columns = canvas.columns();
    if (state.question) {
        const State::Question& question = *state.question;
        // The possible answers have to be visible, whatever the size.
        const bool roomy = columns >= term::width_of(question.choices) + 30;
        const std::string& choices = roomy ? question.choices : question.short_choices;
        const int room = columns - term::width_of(choices) - 1;
        const int after = canvas.write(row, 0, shorten_middle(question.text, std::max(room, 0)), bold(Color::yellow));
        const int end = canvas.write(row, after + (after > 0 ? 1 : 0), choices, bold(Color::yellow));
        canvas.cursor = term::Position{row, std::min(end, columns - 1)};
        return;
    }
    if (state.typing != State::Typing::nothing) {
        const std::string prompt = state.typing == State::Typing::command ? ":" : state.typing == State::Typing::search ? "/" : "filter: ";
        const int begin = canvas.write(row, 0, columns >= 20 ? prompt : prompt.substr(0, 1), bold());
        const term::LineEditor::View view = state.editor.view(columns - begin, cut);
        canvas.write(row, begin, view.shown);
        canvas.cursor = term::Position{row, std::min(begin + view.cursor_column, columns - 1)};
        if (!state.hint.empty() && row >= 2) {
            canvas.fill(row - 1, 0, columns, " ");
            canvas.write(row - 1, 0, term::shorten(state.hint, columns, cut), dim());
        }
        return;
    }
    if (state.message) {
        canvas.write(row, 0, shorten_middle(state.message->text, columns), state.message->is_problem ? bold(Color::red) : bold());
        return;
    }
    if (!state.progress.empty()) {
        canvas.write(row, 0, shorten_middle(state.progress, columns), bold(Color::yellow));
        return;
    }
    canvas.write(row, 0, term::shorten(details(state), columns, cut));
}

void draw_page(Canvas& canvas, const State::Page& page) {
    const std::vector<std::string> lines = wrapped(page.lines, canvas.columns());
    const int height = canvas.rows() - 2;
    canvas.write(0, 0, term::shorten(page.title + "  (Esc closes)", canvas.columns(), cut), bold());
    for (int line = 0; line < height; ++line) {
        const std::size_t index = page.top + static_cast<std::size_t>(line);
        if (index >= lines.size()) break;
        canvas.write(1 + line, 0, lines[index]);
    }
    const std::size_t last = std::min(page.top + static_cast<std::size_t>(height), lines.size());
    canvas.write(canvas.rows() - 1, 0, "line " + std::to_string(last) + " of " + std::to_string(lines.size()), dim());
}

}  // namespace

std::vector<std::string> wrapped(const std::vector<std::string>& lines, int columns) {
    std::vector<std::string> result;
    for (const std::string& line : lines) {
        std::string rest = term::visible(line);
        while (term::width_of(rest) > columns) {
            std::string part = term::clip(rest, columns);
            if (part.empty()) break;
            const std::size_t space = rest[part.size()] == ' ' ? part.size() : part.rfind(' ');
            const bool at_space = space != std::string::npos && part.find_first_not_of(' ') < space;
            if (at_space) part.resize(space);
            rest.erase(0, part.size() + (at_space ? 1 : 0));
            result.push_back(std::move(part));
        }
        result.push_back(std::move(rest));
    }
    return result;
}

std::size_t list_height(int rows) { return static_cast<std::size_t>(std::max(rows - 2, 1)); }

Canvas draw(const State& state, int rows, int columns) {
    Canvas canvas(rows, columns);
    if (rows < 3 || columns < 10) {
        canvas.write(0, 0, "Too small");
        return canvas;
    }
    if (state.page) {
        draw_page(canvas, *state.page);
        return canvas;
    }

    draw_header(canvas, state);
    const int height = rows - 2;
    const auto separator = [&](int column) {
        for (int row = 1; row <= height; ++row) canvas.write(row, column, "│", dim());
    };
    if (columns >= 60) {
        const int width = (columns - 2) / 3;
        draw_parent(canvas, {0, width, 1, height}, state);
        separator(width);
        draw_current(canvas, {width + 1, width, 1, height}, state);
        separator(2 * width + 1);
        // One or two columns that are left over go to the preview.
        draw_preview(canvas, {2 * width + 2, columns - 2 * width - 2, 1, height}, state);
    } else if (columns >= 40) {
        const int width = (columns - 1) / 2;
        draw_current(canvas, {0, width, 1, height}, state);
        separator(width);
        draw_preview(canvas, {width + 1, columns - width - 1, 1, height}, state);
    } else {
        draw_current(canvas, {0, columns, 1, height}, state);
    }
    draw_last_line(canvas, state);
    return canvas;
}

}  // namespace ui
