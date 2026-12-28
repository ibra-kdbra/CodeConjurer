#include "support/pty_program.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace test {
namespace {

using std::chrono::milliseconds;
using std::chrono::steady_clock;

[[noreturn]] void fail(const char* what) { throw std::system_error(errno, std::generic_category(), what); }

struct ExecBlock {
    explicit ExecBlock(const ProgramSetup& setup) : arguments(setup.arguments) {
        for (const auto& [name, value] : setup.environment) environment.push_back(name + "=" + value);
        for (std::string& argument : arguments) argv.push_back(argument.data());
        for (std::string& variable : environment) envp.push_back(variable.data());
        argv.push_back(nullptr);
        envp.push_back(nullptr);
    }
    std::vector<std::string> arguments;
    std::vector<std::string> environment;
    std::vector<char*> argv;
    std::vector<char*> envp;
};

[[noreturn]] void become(const ExecBlock& block, const std::string& directory) {
    if (!directory.empty() && chdir(directory.c_str()) != 0) _exit(126);
    for (const int number : {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGXFSZ, SIGTSTP, SIGWINCH}) ::signal(number, SIG_DFL);
    execve(block.argv[0], block.argv.data(), block.envp.data());
    _exit(127);
}

int status_of(int raw) { return WIFEXITED(raw) ? WEXITSTATUS(raw) : 128 + WTERMSIG(raw); }

}  // namespace

PtyProgram::PtyProgram(const ProgramSetup& setup)
    : shell_takes_over_(setup.shell_takes_over), screen_(setup.rows, setup.columns) {
    master_ = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0) fail("pseudo-terminal");
    const std::string slave = ptsname(master_);
    winsize window{};
    window.ws_row = static_cast<unsigned short>(setup.rows);
    window.ws_col = static_cast<unsigned short>(setup.columns);
    ioctl(master_, TIOCSWINSZ, &window);
    tcgetattr(master_, &before_);

    const ExecBlock block(setup);
    int report[2];
    if (pipe2(report, O_CLOEXEC) != 0) fail("pipe");
    leader_ = fork();
    if (leader_ < 0) fail("fork");
    if (leader_ == 0) {
        // Nothing of the test may stay open here, least of all the other end of this terminal: it would never close.
        for (int other = 3; other < 256; ++other) {
            if (other != report[1]) close(other);
        }
        setsid();
        ::signal(SIGHUP, SIG_IGN);
        ::signal(SIGTTOU, SIG_IGN);
        const int terminal = open(slave.c_str(), O_RDWR);
        if (terminal < 0) _exit(125);
        ioctl(terminal, TIOCSCTTY, 0);
        for (int target = 0; target < 3; ++target) dup2(terminal, target);
        if (terminal > 2) close(terminal);
        const pid_t program = fork();
        if (program == 0) {
            setpgid(0, 0);
            tcsetpgrp(0, getpid());
            ::signal(SIGTTOU, SIG_DFL);
            const pid_t own = getpid();
            if (::write(report[1], &own, sizeof own) != sizeof own) _exit(125);
            become(block, setup.directory);
        }
        for (int target = 0; target < 3; ++target) close(target);
        int raw = 0;
        while (waitpid(program, &raw, setup.shell_takes_over ? WUNTRACED : 0) < 0 || WIFSTOPPED(raw)) {
            if (!WIFSTOPPED(raw)) {
                if (errno == EINTR) continue;
                _exit(124);  // never wait for ever, nobody would notice
            }
            const int own = open("/dev/tty", O_RDWR);
            tcsetpgrp(own, getpgrp());
            close(own);
            raw = 0;
        }
        _exit(status_of(raw));
    }
    close(report[1]);
    if (::read(report[0], &pid_, sizeof pid_) != sizeof pid_) fail("start of the program");
    close(report[0]);
}

PtyProgram::~PtyProgram() {
    if (!status_) {
        kill(pid_, SIGKILL);
        kill(leader_, SIGKILL);
        waitpid(leader_, nullptr, 0);
    }
    if (master_ >= 0) close(master_);
}

void PtyProgram::send(const std::string& bytes) {
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const ssize_t count = ::write(master_, bytes.data() + sent, bytes.size() - sent);
        if (count < 0) fail("write to the terminal");
        sent += static_cast<std::size_t>(count);
    }
}

void PtyProgram::resize(int rows, int columns) {
    // The model needs no more cells than a program may fill.
    screen_.resize(std::min(rows, 500), std::min(columns, 2000));
    winsize window{};
    window.ws_row = static_cast<unsigned short>(rows);
    window.ws_col = static_cast<unsigned short>(columns);
    ioctl(master_, TIOCSWINSZ, &window);
}

void PtyProgram::signal(int number) { kill(pid_, number); }

void PtyProgram::hang_up() {
    close(master_);
    master_ = -1;
}

bool PtyProgram::read_once(int timeout) {
    if (master_ < 0) {
        usleep(static_cast<useconds_t>(timeout) * 1000);
        return false;
    }
    pollfd source{master_, POLLIN, 0};
    if (poll(&source, 1, timeout) <= 0) return false;
    char buffer[65536];
    const ssize_t count = ::read(master_, buffer, sizeof buffer);
    if (count <= 0) {
        // The program has closed its side; its end is noticed elsewhere.
        usleep(1000);
        return false;
    }
    screen_.feed({buffer, static_cast<std::size_t>(count)});
    return true;
}

bool PtyProgram::wait_for(const std::function<bool(const VirtualTerminal&)>& condition, int timeout) {
    const auto deadline = steady_clock::now() + milliseconds(timeout);
    while (!condition(screen_)) {
        if (steady_clock::now() >= deadline) return false;
        read_once(20);
    }
    return true;
}

bool PtyProgram::wait_for_text(const std::string& text, int timeout) {
    return wait_for([&](const VirtualTerminal& screen) { return screen.shows(text); }, timeout);
}

void PtyProgram::read_for(int timeout) {
    const auto deadline = steady_clock::now() + milliseconds(timeout);
    while (steady_clock::now() < deadline) read_once(10);
}

std::optional<int> PtyProgram::wait_for_end(int timeout) { return wait_for_end(timeout, true); }

std::optional<int> PtyProgram::wait_for_end_without_reading(int timeout) { return wait_for_end(timeout, false); }

bool PtyProgram::wait_until_full(int timeout) {
    const auto deadline = steady_clock::now() + milliseconds(timeout);
    int before = 0;
    int unchanged = 0;
    while (steady_clock::now() < deadline) {
        usleep(20000);
        int waiting = 0;
        if (ioctl(master_, FIONREAD, &waiting) != 0) return false;
        unchanged = waiting == before ? unchanged + 1 : 0;
        before = waiting;
        if (waiting >= 2048 && unchanged >= 10) return true;
    }
    return false;
}

std::optional<int> PtyProgram::wait_for_end(int timeout, bool reading) {
    const auto deadline = steady_clock::now() + milliseconds(timeout);
    while (!status_) {
        int raw = 0;
        if (waitpid(leader_, &raw, WNOHANG) == leader_) {
            status_ = status_of(raw);
            while (master_ >= 0 && read_once(0)) {
            }
            break;
        }
        if (steady_clock::now() >= deadline) return std::nullopt;
        if (reading) {
            read_once(5);
        } else {
            usleep(5000);
        }
    }
    return status_;
}

bool PtyProgram::wait_for_stop(int timeout) {
    const auto deadline = steady_clock::now() + milliseconds(timeout);
    while (steady_clock::now() < deadline) {
        std::ifstream file("/proc/" + std::to_string(pid_) + "/stat");
        std::string line;
        std::getline(file, line);
        // State, parent, group, session, terminal and the group in its foreground follow the name.
        std::istringstream fields(line.substr(std::min(line.rfind(')') + 1, line.size())));
        std::string state;
        long parent = 0, group = 0, session = 0, terminal = 0, foreground = 0;
        fields >> state >> parent >> group >> session >> terminal >> foreground;
        if (state == "T" && (!shell_takes_over_ || foreground != group)) {
            while (read_once(0)) {
            }
            return true;
        }
        read_once(5);
    }
    return false;
}

bool PtyProgram::settings_are_restored() const {
    termios now{};
    if (tcgetattr(master_, &now) != 0) return false;
    return now.c_iflag == before_.c_iflag && now.c_oflag == before_.c_oflag && now.c_cflag == before_.c_cflag &&
           now.c_lflag == before_.c_lflag && now.c_cc[VQUIT] == before_.c_cc[VQUIT];
}

bool PtyProgram::settings_are_raw() const {
    termios now{};
    return tcgetattr(master_, &now) == 0 && (now.c_lflag & (ICANON | ECHO)) == 0;
}

Output run(const ProgramSetup& setup, const std::string& input) {
    int in[2];
    int out[2];
    int err[2];
    if (pipe2(in, O_CLOEXEC) != 0 || pipe2(out, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0) fail("pipe");
    const ExecBlock block(setup);
    const pid_t child = fork();
    if (child < 0) fail("fork");
    if (child == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        become(block, setup.directory);
    }
    close(in[0]);
    close(out[1]);
    close(err[1]);
    [[maybe_unused]] const ssize_t written = ::write(in[1], input.data(), input.size());
    close(in[1]);

    Output result;
    pollfd sources[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
    std::string* targets[2] = {&result.out, &result.err};
    int open_sources = 2;
    while (open_sources > 0) {
        if (poll(sources, 2, 30000) <= 0) {
            kill(child, SIGKILL);
            break;
        }
        for (int index = 0; index < 2; ++index) {
            if (sources[index].revents == 0) continue;
            char buffer[65536];
            const ssize_t count = ::read(sources[index].fd, buffer, sizeof buffer);
            if (count > 0) {
                targets[index]->append(buffer, static_cast<std::size_t>(count));
            } else {
                sources[index].fd = -1;
                --open_sources;
            }
        }
    }
    close(out[0]);
    close(err[0]);
    int raw = 0;
    waitpid(child, &raw, 0);
    result.status = status_of(raw);
    return result;
}

}  // namespace test
