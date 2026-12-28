#include "support/app_rig.hpp"

#include <algorithm>

#include "support/virtual_terminal.hpp"
#include "term/keys.hpp"
#include "term/painter.hpp"
#include "term/text.hpp"
#include "ui/view.hpp"

namespace test {

using std::chrono::steady_clock;

AppRig::AppRig() : os(std::make_shared<FencedOs>(sandbox)) {
    settings.home = sandbox.home();
    settings.trash = sandbox.trash();
    settings.run_program = [this](const ui::ProgramCall& call) {
        programs.push_back(call);
        return program_problem;
    };
}

void AppRig::start(const std::string& directory, const std::string& select) {
    app = std::make_unique<ui::App>(os, threads ? model::Background::threads([] {}) : model::Background::immediate(), settings,
                                    sandbox.place(directory), select);
    app->resize(rows, columns);
    settle();
    app->draw();
}

void AppRig::settle(std::chrono::milliseconds patience) { app->settle(steady_clock::now() + patience); }

void AppRig::keys(const std::string& bytes) {
    term::KeyDecoder decoder;
    decoder.feed(bytes);
    decoder.give_up();
    while (const auto key = decoder.next()) {
        app->press(*key);
        settle();
        app->draw();
    }
}

void AppRig::command(const std::string& line) { keys(":" + line + "\r"); }

void AppRig::resize(int new_rows, int new_columns) {
    rows = new_rows;
    columns = new_columns;
    app->resize(rows, columns);
    app->draw();
}

void AppRig::refresh() {
    app->refresh();
    settle();
}

std::string AppRig::line(int row) {
    const term::Canvas canvas = draw();
    return canvas.text(row < 0 ? canvas.rows() + row : row);
}

std::vector<std::string> AppRig::lines() {
    const term::Canvas canvas = draw();
    std::vector<std::string> lines;
    for (int row = 0; row < canvas.rows(); ++row) lines.push_back(canvas.text(row));
    return lines;
}

std::string AppRig::all() {
    std::string text;
    for (const std::string& line : lines()) text += line + "\n";
    return text;
}

std::string AppRig::styled_line(int row) {
    const term::Canvas canvas = draw();
    if (row < 0) row += canvas.rows();
    std::string text;
    term::Style before;
    for (int column = 0; column < canvas.columns(); ++column) {
        const term::Cell& cell = canvas.at(row, column);
        if (cell.style != before) {
            before = cell.style;
            std::string marks;
            if (before.bold) marks += '1';
            if (before.dim) marks += '2';
            if (before.underline) marks += '4';
            if (before.reverse) marks += '7';
            if (before.color != term::Color::standard) marks += "?rgyobmc"[static_cast<int>(before.color)];
            text += "{" + marks + "}";
        }
        text += cell.glyph;
    }
    return text.substr(0, text.find_last_not_of(' ') + 1);
}

std::vector<std::string> AppRig::trashed() const {
    return sandbox.exists("/home/.local/share/Trash/files") ? sandbox.names("/home/.local/share/Trash/files")
                                                            : std::vector<std::string>{};
}

std::string broken_rule(ui::App& app, const term::Canvas& canvas) {
    // What a real terminal would show of it.
    VirtualTerminal terminal(canvas.rows(), canvas.columns());
    terminal.feed("\x1b[?1049h\x1b[?7l");
    terminal.feed(term::Painter(term::ColorDepth::extended).show(canvas));
    if (!terminal.errors().empty()) return "not allowed in a terminal: " + terminal.errors()[0];
    if (!terminal.misplaced().empty()) return "outside of the picture: " + terminal.misplaced()[0];
    for (int row = 0; row < canvas.rows(); ++row) {
        if (terminal.line(row) != canvas.text(row)) return "line " + std::to_string(row) + " differs: " + terminal.line(row);
        if (term::width_of(terminal.line(row)) > canvas.columns()) return "line " + std::to_string(row) + " is too long";
    }
    if (canvas.cursor && (canvas.cursor->row >= canvas.rows() || canvas.cursor->column >= canvas.columns() ||
                          canvas.cursor->row < 0 || canvas.cursor->column < 0)) {
        return "the cursor is outside";
    }

    const ui::State& state = app.state();
    const model::Browser& browser = state.browser;
    if ((browser.count() == 0) != (browser.selected() == nullptr)) return "the list and the selection do not match";
    if (canvas.rows() < 3 || canvas.columns() < 10 || state.page) return {};
    int reversed = 0;
    int selected_row = -1;
    for (int row = 0; row < canvas.rows(); ++row) {
        bool here = false;
        for (int column = 0; column < canvas.columns(); ++column) here = here || canvas.at(row, column).style.reverse;
        if (here) ++reversed, selected_row = row;
    }
    // The line above the command line may cover the list for a moment.
    const bool covered = state.typing != ui::State::Typing::nothing && !state.hint.empty();
    if (browser.count() == 0) return reversed == 0 ? "" : "something is selected in an empty list";
    if (reversed == 0 && covered) return {};
    if (reversed != 1) return std::to_string(reversed) + " selected lines";
    const auto first = term::UnitReader(browser.selected()->name).next();
    if (first->width == 1 && canvas.text(selected_row).find(first->shown) == std::string::npos) {
        return "the selected line does not show \"" + term::visible(browser.selected()->name) + "\"";
    }
    return {};
}

}  // namespace test
