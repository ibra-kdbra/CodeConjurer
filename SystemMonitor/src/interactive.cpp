#include "interactive.hpp"

#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>

#include "app_time.hpp"
#include "proc/signals.hpp"
#include "screen/monitor.hpp"
#include "term/session.hpp"
#include "term/text.hpp"

namespace app {
namespace {

using std::chrono::steady_clock;

std::string result_of_signal(const screen::Request& request) {
    if (request.target.number == static_cast<std::uint64_t>(getpid())) {
        // After KILL nobody could give the terminal back.
        raise(SIGTERM);
        return {};
    }
    const std::string number = std::to_string(request.target.number);
    const std::string name = request.signal == SIGKILL ? "KILL" : "TERM";
    const auto error = proc::send_signal(request.target.number, request.target.start, request.signal);
    if (!error) return name + " was sent to " + number;
    if (error == std::errc::no_such_process) return "process " + number + " has already ended";
    return name + " to " + number + ": " + error.message();
}

}  // namespace

int run_interactive(const Options& options, const model::Selection& selection, proc::Reader& reader,
                    model::Sampler& sampler, term::ColorDepth colors) {
    screen::Settings settings;
    settings.order = options.order;
    settings.selection = selection;
    settings.user = options.user;
    settings.interval = options.interval;
    settings.per_core = options.per_core;
    const bool only_ascii = !term::locale_is_utf8();
    settings.ascii = options.ascii || only_ascii;
    settings.can_signal = reader.places().is_live();

    // The first reading happens before the terminal is taken, so an error is an ordinary message.
    screen::Monitor monitor(settings);
    monitor.update(take_snapshot(reader, sampler));

    term::Session session(STDIN_FILENO, STDOUT_FILENO);
    term::Painter painter(colors);
    const auto fit = [&] {
        const term::Size size = session.size();
        monitor.resize(size.rows, size.columns);
        painter.forget();
    };
    fit();

    // The first picture has no processor values yet and is followed by a complete one after a short measurement.
    auto last_picture = steady_clock::now();
    auto next_picture = last_picture + std::min(seconds(options.interval), seconds(0.25));
    unsigned long pictures = 0;
    for (;;) {
        term::Canvas canvas = monitor.draw();
        if (only_ascii) canvas.reduce_to_ascii();
        const std::string changes = painter.show(canvas);
        if (!session.write(changes) && !session.asked_to_end()) return 1;
        if (options.count && pictures >= *options.count) return 0;

        const bool paused = monitor.state().paused;
        const auto far = steady_clock::now() + std::chrono::hours(1);
        const term::Happened happened = session.wait(paused ? far : next_picture);
        if (happened.signal == SIGHUP || happened.closed) return 1;
        if (happened.signal != 0) return 0;
        if (happened.suspend) {
            session.suspend();
            fit();
        }
        if (happened.resized) fit();

        bool renew = false;
        for (const term::Key& key : happened.keys) {
            const screen::Request request = monitor.press(key);
            switch (request.kind) {
                case screen::Request::Kind::nothing: break;
                case screen::Request::Kind::end: return 0;
                case screen::Request::Kind::renew: renew = true; break;
                case screen::Request::Kind::change_interval:
                    next_picture = last_picture + seconds(monitor.state().interval);
                    break;
                case screen::Request::Kind::signal: monitor.show_message(result_of_signal(request)); break;
            }
        }

        const auto now = steady_clock::now();
        if (renew || (!monitor.state().paused && now >= next_picture)) {
            monitor.update(take_snapshot(reader, sampler));
            ++pictures;
            last_picture = now;
            next_picture = now + seconds(monitor.state().interval);
        }
    }
}

}  // namespace app
