#include <poll.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "app_time.hpp"
#include "interactive.hpp"
#include "options.hpp"
#include "report/json_report.hpp"
#include "report/text_report.hpp"
#include "term/terminal_type.hpp"
#include "term/text.hpp"

namespace {

constexpr int status_failure = 1;
constexpr int status_wrong_use = 2;

volatile sig_atomic_t end_requested = 0;
extern "C" void request_end(int) { end_requested = 1; }

int complain(const std::string& message, int status) {
    std::cerr << "monitor: " << message << "\n";
    return status;
}

// Writes everything to standard output. A reader that has gone away, as in "monitor --count 100 | head", is no reason
// for a message, everything else is.
int write_output(std::string_view text) {
    pollfd output{STDOUT_FILENO, POLLOUT, 0};
    while (!text.empty()) {
        std::size_t most = text.size();
        if (end_requested) {
            // The rest of a picture still goes out. But a reader that takes nothing must not prevent the end, so there are
            // only pieces for which a pipe has space.
            if (poll(&output, 1, 100) <= 0) return 0;
            most = std::min<std::size_t>(most, PIPE_BUF);
        }
        const ssize_t written = write(STDOUT_FILENO, text.data(), most);
        if (written >= 0) {
            text.remove_prefix(static_cast<std::size_t>(written));
        } else if (errno == EAGAIN) {
            // The program at the other end of the pipe may have asked for calls that do not wait.
            poll(&output, 1, -1);
        } else if (errno == EPIPE) {
            return status_failure;
        } else if (errno != EINTR) {
            return complain(std::string("writing the output: ") + std::strerror(errno), status_failure);
        }
    }
    return 0;
}

// False if the program was asked to end in the meantime.
bool sleep_for(double seconds) {
    timespec left{};
    left.tv_sec = static_cast<time_t>(seconds);
    left.tv_nsec = static_cast<long>((seconds - static_cast<double>(left.tv_sec)) * 1e9);
    while (!end_requested && nanosleep(&left, &left) != 0 && errno == EINTR) {
    }
    return !end_requested;
}

int run_reports(const app::Options& options, const model::Selection& selection, proc::Reader& reader,
                model::Sampler& sampler) {
    struct sigaction action{};
    action.sa_handler = request_end;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);

    // Processor use needs two readings. Half a second is enough to be useful, a chosen interval is respected.
    app::take_snapshot(reader, sampler);
    if (!sleep_for(options.interval_given ? options.interval : 0.5)) return 0;

    const bool json = options.output == app::Output::json;
    const std::size_t usual_lines = json ? 0 : 10;
    const std::size_t lines = options.lines.value_or(usual_lines);
    const unsigned long count = options.count.value_or(1);
    for (unsigned long picture = 1;; ++picture) {
        const model::Snapshot snapshot = app::take_snapshot(reader, sampler);
        std::vector<std::size_t> positions = model::arrange(snapshot, options.order, selection);
        if (lines > 0 && positions.size() > lines) positions.resize(lines);
        std::string text;
        if (json) {
            text = report::json_report(snapshot, positions);
        } else {
            if (picture > 1) text = "\n";
            text += report::text_report(snapshot, positions, {options.per_core, term::locale_is_utf8()});
        }
        const int status = write_output(text);
        if (status != 0 || picture == count || !sleep_for(options.interval)) return status;
    }
}

int run(const std::vector<std::string>& arguments) {
    const app::ParsedOptions parsed = app::parse_options(arguments);
    if (!parsed.error.empty()) return complain(parsed.error + "\nTry \"monitor --help\".", status_wrong_use);
    app::Options options = parsed.options;
    if (options.help) return write_output(app::help_text());
    if (options.version) return write_output("monitor " MONITOR_VERSION "\n");

    // Without a terminal the program is useful all the same: it writes one picture.
    if (options.output == app::Output::automatic && !isatty(STDOUT_FILENO)) options.output = app::Output::text;
    const bool interactive = options.output == app::Output::automatic;
    term::TerminalType terminal;
    if (interactive) {
        if (!isatty(STDIN_FILENO)) {
            return complain("standard input is not a terminal, so there are no keys; use --once for text", status_wrong_use);
        }
        const char* type = std::getenv("TERM");
        terminal = term::examine_terminal(type ? type : "", term::terminfo_directories());
        if (!terminal.usable) return complain(terminal.problem + "; use --once for text", status_wrong_use);
        const char* no_color = std::getenv("NO_COLOR");
        if (options.no_color || (no_color && *no_color)) terminal.colors = term::ColorDepth::none;
    }

    proc::Places places;
    places.proc = options.proc;
    places.etc = options.etc;
    // The limits of the running system say nothing about a saved state.
    if (!options.cgroup.empty() || !places.is_live()) places.cgroup = options.cgroup;
    proc::Reader reader(places);

    model::Selection selection;
    selection.text = options.filter;
    if (!options.user.empty()) {
        selection.user = reader.users().number_of(options.user);
        if (!selection.user) return complain("there is no user \"" + term::visible(options.user) + "\"", status_wrong_use);
    }

    model::SamplerSettings settings;
    const long ticks = sysconf(_SC_CLK_TCK);
    if (ticks > 0) settings.ticks_per_second = static_cast<std::uint64_t>(ticks);
    settings.relative_to_computer = options.relative_to_computer;
    model::Sampler sampler(settings);

    return interactive ? app::run_interactive(options, selection, reader, sampler, terminal.colors)
                       : run_reports(options, selection, reader, sampler);
}

}  // namespace

int main(int argc, char** argv) {
    // Reported as an error of write() instead, so that the status is the documented one.
    signal(SIGPIPE, SIG_IGN);
    try {
        return run(std::vector<std::string>(argv + 1, argv + argc));
    } catch (const std::system_error& error) {
        return complain(term::visible(error.what()), status_failure);
    } catch (const std::exception& error) {
        return complain(std::string("internal error: ") + error.what(), status_failure);
    }
}
