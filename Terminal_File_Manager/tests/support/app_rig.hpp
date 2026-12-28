// The file manager without a terminal, in a sandbox: keys go in, pictures come out.
#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "support/fenced_os.hpp"
#include "support/sandbox.hpp"
#include "ui/app.hpp"

namespace test {

class AppRig {
public:
    AppRig();

    // Starts in this directory of the sandbox. To be called when the first entries exist.
    void start(const std::string& directory = {}, const std::string& select = {});

    // The bytes that a terminal would send, one key after the other. After each one everything is finished.
    void keys(const std::string& bytes);
    // Opens the command line, types the text and presses Enter.
    void command(const std::string& line);
    void resize(int new_rows, int new_columns);
    void refresh();
    // Without threads everything is finished at once. With them this waits, at most for that time.
    void settle(std::chrono::milliseconds patience = std::chrono::seconds(20));

    term::Canvas draw() { return app->draw(); }
    std::string line(int row);  // negative: from the end
    std::string last_line() { return line(-1); }
    std::vector<std::string> lines();
    std::string all();
    bool shows(const std::string& text) { return all().find(text) != std::string::npos; }
    // The text with the attributes in front of the cells they begin at: "{1;c}" is bold and cyan.
    std::string styled_line(int row);

    const model::Browser& browser() const { return app->state().browser; }
    std::string selected() const { return browser().selected() ? browser().selected()->name : "<none>"; }
    // The message without the limits of the last line; empty if there is none.
    std::string message() const { return app->state().message ? app->state().message->text : std::string(); }
    std::vector<std::string> trashed() const;

    const Sandbox sandbox;
    std::shared_ptr<FencedOs> os;
    ui::Settings settings;  // may be changed before start()
    bool threads = false;
    int rows = 24;
    int columns = 80;
    std::vector<ui::ProgramCall> programs;  // that were called
    std::string program_problem;            // what the next ones answer
    std::unique_ptr<ui::App> app;
};

// The rules for every picture, whatever happens. Reports what is wrong, or nothing.
std::string broken_rule(ui::App& app, const term::Canvas& canvas);

}  // namespace test
