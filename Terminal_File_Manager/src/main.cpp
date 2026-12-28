#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "interactive.hpp"
#include "options.hpp"
#include "start.hpp"
#include "term/terminal_type.hpp"
#include "term/text.hpp"

namespace {

constexpr int status_failure = 1;
constexpr int status_wrong_use = 2;

int complain(const std::string& message, int status) {
    std::cerr << "tfm: " << message << "\n";
    return status;
}

std::string variable(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

int write_output(std::string_view text) {
    while (!text.empty()) {
        const ssize_t written = write(STDOUT_FILENO, text.data(), text.size());
        if (written < 0 && errno == EINTR) continue;
        if (written < 0) return complain(std::string("writing the output: ") + std::strerror(errno), status_failure);
        text.remove_prefix(static_cast<std::size_t>(written));
    }
    return 0;
}

std::string home_directory() {
    std::string home = variable("HOME");
    if (home.empty() || home[0] != '/') {
        const passwd* user = getpwuid(getuid());
        home = user && user->pw_dir ? user->pw_dir : "";
    }
    return home.empty() || home[0] != '/' ? std::string() : files::normalized(home);
}

ui::Settings settings_from(const app::Options& options) {
    ui::Settings settings;
    settings.order = options.order;
    settings.show_hidden = options.show_hidden;
    settings.read_only = options.read_only;
    settings.is_root = geteuid() == 0;
    settings.home = home_directory();
    // As the specification of the base directories says, a relative path does not count.
    std::string data = variable("XDG_DATA_HOME");
    if (data.empty() || data[0] != '/') data = settings.home.empty() ? "" : files::join(settings.home, ".local/share");
    if (!data.empty()) settings.trash = files::join(data, "Trash");
    settings.visual = variable("VISUAL");
    settings.editor = variable("EDITOR");
    if (const std::string shell = variable("SHELL"); !shell.empty()) settings.shell = shell;
    settings.mask = umask(0);
    umask(settings.mask);
    return settings;
}

int run(const std::vector<std::string>& arguments) {
    const app::ParsedOptions parsed = app::parse_options(arguments);
    if (!parsed.error.empty()) return complain(parsed.error + "\nTry \"tfm --help\".", status_wrong_use);
    const app::Options& options = parsed.options;
    if (options.help) return write_output(app::help_text());
    if (options.version) return write_output("tfm " TFM_VERSION "\n");

    if (!isatty(STDIN_FILENO)) return complain("standard input is not a terminal", status_wrong_use);
    if (!isatty(STDOUT_FILENO)) return complain("standard output is not a terminal", status_wrong_use);
    term::TerminalType terminal = term::examine_terminal(variable("TERM"), term::terminfo_directories());
    if (!terminal.usable) return complain(terminal.problem, status_wrong_use);
    if (options.no_color || !variable("NO_COLOR").empty()) terminal.colors = term::ColorDepth::none;

    const auto os = std::make_shared<files::Os>();
    app::Start start;
    try {
        start = app::find_start(*os, options.path, variable("PWD"));
    } catch (const files::Failure& failure) {
        return complain("\"" + term::visible(failure.entry) + "\": " + failure.reason(), status_wrong_use);
    }

    // Opened now, so that a mistake is noticed at the start. The path may be relative, and what it contains stays until
    // there is something to write.
    files::Handle cwd_file;
    if (!options.cwd_file.empty()) {
        cwd_file = files::Handle(os->open_at(AT_FDCWD, options.cwd_file, O_WRONLY | O_CREAT | O_NOCTTY, 0600));
        if (!cwd_file) {
            const std::string reason = std::strerror(errno);
            return complain("\"" + term::visible(options.cwd_file) + "\": " + reason, status_wrong_use);
        }
    }

    const app::End end = app::run_interactive(os, settings_from(options), std::move(start), terminal.colors);
    if (cwd_file) {
        const bool emptied = os->set_size(cwd_file.get(), 0) == 0 || errno == EINVAL;  // not possible for a pipe
        const std::string& path = end.directory;
        std::size_t written = 0;
        while (emptied && written < path.size()) {
            const ssize_t count = os->write_some(cwd_file.get(), path.data() + written, path.size() - written);
            if (count <= 0) break;
            written += static_cast<std::size_t>(count);
        }
        if (!emptied || written < path.size()) {
            const std::string reason = std::strerror(errno);
            return complain("\"" + term::visible(options.cwd_file) + "\": " + reason, status_failure);
        }
    }
    return end.status;
}

}  // namespace

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    try {
        return run(std::vector<std::string>(argv + 1, argv + argc));
    } catch (const files::Failure& failure) {
        return complain("\"" + term::visible(failure.entry) + "\": " + failure.reason(), status_failure);
    } catch (const std::system_error& error) {
        return complain(error.what(), status_failure);  // the system refuses something necessary, for example a pipe
    } catch (const std::exception& error) {
        return complain(std::string("internal error: ") + error.what(), status_failure);
    }
}
