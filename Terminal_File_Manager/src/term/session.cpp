#include "term/session.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

namespace term {
namespace {

// Alternative screen, no automatic line breaks, hidden cursor, marks around pasted text.
constexpr char start_sequence[] = "\x1b[?1049h\x1b[?7l\x1b[?25l\x1b[?2004h";
constexpr char end_sequence[] = "\x1b[0m\x1b[?2004l\x1b[?25h\x1b[?7h\x1b[?1049l";

constexpr int ending_signals[] = {SIGINT, SIGTERM, SIGHUP};
// SIGQUIT is meant to end a program with a core dump, so it is treated like a crash.
constexpr int crash_signals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGQUIT};
// These have no meaning here, but they end a program as well, for example at a limit of processor time.
std::vector<int> other_signals() {
    std::vector<int> numbers = {SIGUSR1, SIGUSR2, SIGALRM, SIGVTALRM, SIGPROF, SIGXCPU, SIGXFSZ, SIGSYS, SIGTRAP, SIGIO};
#ifdef SIGPWR
    numbers.push_back(SIGPWR);
#endif
#ifdef SIGSTKFLT
    numbers.push_back(SIGSTKFLT);
#endif
    // Those that the library needs for itself are outside of these limits.
    for (int number = SIGRTMIN; number <= SIGRTMAX; ++number) numbers.push_back(number);
    return numbers;
}

// Everything below is used by signal handlers, so it consists of plain data and lock-free atomics.
int wake_pipe[2] = {-1, -1};
std::atomic<int> end_signal{0};
std::atomic<bool> size_changed{false};
std::atomic<bool> stop_wanted{false};
std::atomic<bool> continued{false};
std::atomic<bool> wake_called{false};
std::atomic<bool> terminal_taken{false};
int crash_input = -1;
int crash_output = -1;
termios crash_settings{};

void ring() {
    const int error = errno;
    if (wake_pipe[1] >= 0) {
        // A full pipe is enough to end the waiting, so the result does not matter.
        [[maybe_unused]] const ssize_t written = ::write(wake_pipe[1], "!", 1);
    }
    errno = error;
}

extern "C" void note_signal(int number) {
    if (number == SIGWINCH) {
        size_changed = true;
    } else if (number == SIGTSTP) {
        // While another program has the terminal, Ctrl-Z is meant for that one.
        if (terminal_taken) stop_wanted = true;
    } else if (number == SIGCONT) {
        continued = true;
    } else if (number != SIGINT || terminal_taken) {
        // While another program has the terminal, Ctrl-C is meant for that one.
        end_signal = number;
    }
    ring();
}

// In the background the settings are those of the shell, and changing them would stop the program. Without a foreground
// group this is not the terminal of this session, and nobody else looks after its settings.
bool settings_are_ours(int terminal) {
    const pid_t foreground = tcgetpgrp(terminal);
    return foreground < 0 || foreground == getpgrp();
}

extern "C" void restore_after_crash(int number) {
    if (terminal_taken.exchange(false)) {
        [[maybe_unused]] const ssize_t written = ::write(crash_output, end_sequence, sizeof end_sequence - 1);
        if (settings_are_ours(crash_input)) tcsetattr(crash_input, TCSANOW, &crash_settings);
    }
    signal(number, SIG_DFL);
    raise(number);
}

void handle(int number, void (*handler)(int)) {
    struct sigaction action{};
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    sigaction(number, &action, nullptr);
}

void prepare_wake_pipe() {
    if (wake_pipe[0] >= 0) return;
    if (pipe(wake_pipe) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
    for (const int end : wake_pipe) {
        fcntl(end, F_SETFD, FD_CLOEXEC);
        fcntl(end, F_SETFL, O_NONBLOCK);
    }
}

}  // namespace

void wake() {
    wake_called = true;
    ring();
}

Session::Session(int input, int output) : input_(input), output_(output) {
    if (tcgetattr(input_, &before_) != 0) throw std::system_error(errno, std::generic_category(), "terminal");
    prepare_wake_pipe();
    end_signal = 0;
    crash_input = input_;
    crash_output = output_;
    crash_settings = before_;
    for (const int number : ending_signals) handle(number, note_signal);
    for (const int number : {SIGWINCH, SIGTSTP, SIGCONT}) handle(number, note_signal);
    for (const int number : crash_signals) handle(number, restore_after_crash);
    for (const int number : other_signals()) {
        struct sigaction now{};
        sigaction(number, nullptr, &now);
        if (now.sa_handler == SIG_DFL) handle(number, restore_after_crash);  // what is ignored stays ignored
    }
    signal(SIGPIPE, SIG_IGN);
    enter();
}

Session::~Session() {
    leave();
    for (const int number : ending_signals) signal(number, SIG_DFL);
    for (const int number : {SIGWINCH, SIGTSTP, SIGCONT}) signal(number, SIG_DFL);
    for (const int number : crash_signals) signal(number, SIG_DFL);
    for (const int number : other_signals()) {
        struct sigaction now{};
        sigaction(number, nullptr, &now);
        if (now.sa_handler == restore_after_crash) signal(number, SIG_DFL);
    }
}

void Session::enter() {
    if (active_) return;
    termios settings = before_;
    settings.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INLCR | IGNCR | INPCK | ISTRIP | IXON);
    settings.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    settings.c_cflag |= CS8;
    settings.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL | ICANON | IEXTEN);
    // Ctrl-C and Ctrl-Z stay signals, so they work even if the program should hang. Ctrl-\ would leave the terminal in
    // disorder and is switched off.
    settings.c_lflag |= ISIG;
    settings.c_cc[VQUIT] = _POSIX_VDISABLE;
    settings.c_cc[VMIN] = 1;
    settings.c_cc[VTIME] = 0;
    do {
        // In the background this call stops the program until it is in the foreground again. A program that has to end
        // would stay there for ever, so it does not take the terminal any more.
        if (asked_to_end()) return;
    } while (tcsetattr(input_, TCSANOW, &settings) != 0 && errno == EINTR);
    active_ = true;
    terminal_taken = true;
    write(start_sequence);
}

void Session::leave() {
    if (!active_) return;
    active_ = false;
    terminal_taken = false;
    // Written directly: write() gives up as soon as the program was asked to end, but this has to be tried always. A
    // terminal that takes nothing any more must not hold the program back.
    pollfd wanted{output_, POLLOUT, 0};
    if (poll(&wanted, 1, 200) > 0) {
        [[maybe_unused]] const ssize_t written = ::write(output_, end_sequence, sizeof end_sequence - 1);
    }
    if (settings_are_ours(input_)) tcsetattr(input_, TCSANOW, &before_);
}

void Session::suspend() {
    leave();
    signal(SIGTSTP, SIG_DFL);
    raise(SIGTSTP);
    handle(SIGTSTP, note_signal);
    enter();
}

Size Session::size() const {
    winsize window{};
    if (ioctl(output_, TIOCGWINSZ, &window) == 0 && window.ws_row > 0 && window.ws_col > 0) {
        // Any program can set any size. A picture for one of 65535 x 65535 would need more memory than there is.
        return {std::min<int>(window.ws_row, largest_size.rows), std::min<int>(window.ws_col, largest_size.columns)};
    }
    return {};
}

bool Session::asked_to_end() const { return end_signal != 0; }

bool Session::write(std::string_view bytes) {
    if (!active_) return false;
    while (!bytes.empty()) {
        std::size_t most = bytes.size();
        if (asked_to_end()) {
            // The rest of a picture still goes out. But a terminal that takes nothing, for example behind a broken
            // connection, must not prevent the end, so there are only small pieces for which it has space.
            pollfd wanted{output_, POLLOUT, 0};
            if (poll(&wanted, 1, 100) <= 0) return false;
            most = std::min<std::size_t>(most, 256);
        }
        const ssize_t written = ::write(output_, bytes.data(), most);
        if (written >= 0) {
            bytes.remove_prefix(static_cast<std::size_t>(written));
        } else if (errno == EAGAIN) {
            pollfd wanted{output_, POLLOUT, 0};
            poll(&wanted, 1, 100);
        } else if (errno != EINTR) {
            return false;
        }
    }
    return true;
}

void Session::collect_signals(Happened& happened) {
    char buffer[64];
    while (::read(wake_pipe[0], buffer, sizeof buffer) > 0) {
    }
    if (size_changed.exchange(false)) happened.resized = true;
    if (wake_called.exchange(false)) happened.woken = true;
    if (stop_wanted.exchange(false)) happened.suspend = true;
    if (continued.exchange(false)) {
        // Whoever had the terminal in between may have changed its settings.
        if (active_) {
            active_ = false;
            enter();
            active_ = true;  // also if it was not taken again: there is still a picture to remove
        }
        happened.resized = true;
    }
    happened.signal = end_signal.load();
}

Happened Session::wait(std::chrono::steady_clock::time_point deadline) {
    using std::chrono::milliseconds;
    using std::chrono::steady_clock;
    Happened happened;
    for (;;) {
        const auto now = steady_clock::now();
        auto until = deadline;
        const int patience = decoder_.patience();
        const auto key_deadline = last_input_ + milliseconds(patience);
        if (patience >= 0) until = std::min(until, key_deadline);
        const auto left = std::chrono::ceil<milliseconds>(until - now).count();

        pollfd sources[2] = {{input_, POLLIN, 0}, {wake_pipe[0], POLLIN, 0}};
        const int ready = poll(sources, 2, static_cast<int>(std::clamp<long long>(left, 0, 3'600'000)));
        collect_signals(happened);

        if (ready > 0 && sources[0].revents != 0) {
            char buffer[4096];
            const ssize_t count = ::read(input_, buffer, sizeof buffer);
            if (count > 0) {
                decoder_.feed({buffer, static_cast<std::size_t>(count)});
                last_input_ = steady_clock::now();
            } else if (count == 0 || (errno != EINTR && errno != EAGAIN)) {
                happened.closed = true;
            }
        } else if (patience >= 0 && steady_clock::now() >= key_deadline) {
            decoder_.give_up();
            last_input_ = steady_clock::now();  // what is still pending gets its own time
        }
        while (auto key = decoder_.next()) happened.keys.push_back(std::move(*key));

        if (!happened.keys.empty() || happened.resized || happened.woken || happened.signal || happened.suspend ||
            happened.closed || steady_clock::now() >= deadline) {
            return happened;
        }
    }
}

}  // namespace term
