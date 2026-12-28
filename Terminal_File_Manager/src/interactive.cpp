#include "interactive.hpp"

#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>

#include "child.hpp"
#include "term/session.hpp"
#include "term/text.hpp"

namespace app {

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;

End run_interactive(std::shared_ptr<files::Os> os, ui::Settings settings, Start start, term::ColorDepth colors) {
    const bool only_ascii = !term::locale_is_utf8();
    // Declared first, because the program refers to them.
    std::unique_ptr<term::Session> session;
    term::Painter painter(colors);
    ui::App* running = nullptr;
    const auto fit = [&] {
        const term::Size size = session->size();
        running->resize(size.rows, size.columns);
        painter.forget();
    };

    settings.run_program = [&](const ui::ProgramCall& call) {
        session->leave();
        const std::string problem = run_child({call.arguments, call.directory.handle->get(), call.directory.path, call.look_only},
                                              [&] { return session->asked_to_end(); });
        session->enter();
        fit();
        return problem;
    };
    // The first reading happens before the terminal is taken, so an error is an ordinary message.
    ui::App manager(std::move(os), model::Background::threads(term::wake), std::move(settings), std::move(start.place),
                    start.select);
    running = &manager;
    session = std::make_unique<term::Session>(STDIN_FILENO, STDOUT_FILENO);
    fit();

    End end;
    // A running action needs the time to remove its unfinished copy. If a file system does not answer, it is left alone.
    const auto finish = [&](int status) {
        const bool clean = manager.stop_working(steady_clock::now() + seconds(5));
        end.status = clean ? status : 1;
        end.directory = manager.state().browser.here().path;
        return end;
    };

    auto next_refresh = steady_clock::now() + seconds(1);
    for (;;) {
        // Usually the preview is ready at once. Waiting a moment for it avoids a picture that says "loading".
        manager.settle(steady_clock::now() + milliseconds(15));
        term::Canvas canvas = manager.draw();
        if (only_ascii) canvas.reduce_to_ascii();
        if (!session->write(painter.show(canvas)) && !session->asked_to_end()) return finish(1);

        auto deadline = next_refresh;
        if (manager.is_working()) deadline = std::min(deadline, steady_clock::now() + milliseconds(200));
        const term::Happened happened = session->wait(deadline);
        if (happened.signal == SIGHUP || happened.closed) return finish(1);
        if (happened.signal != 0) return finish(0);
        if (happened.suspend) {
            session->suspend();
            fit();
        }
        if (happened.resized) fit();
        for (const term::Key& key : happened.keys) {
            manager.press(key);
            if (manager.ended()) return finish(0);
        }
        const auto before = steady_clock::now();
        if (before >= next_refresh) {
            manager.refresh();
            // A directory that takes long must not keep the program busy all the time.
            const auto after = steady_clock::now();
            next_refresh = after + std::max<steady_clock::duration>(seconds(1), 4 * (after - before));
        }
    }
}

}  // namespace app
