#include "password.hpp"

#include "filelock/crypto.hpp"
#include "filelock/failure.hpp"
#include "filelock/names.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <functional>

namespace filelock::app {
namespace {

[[noreturn]] void failUsage(const std::string& message) { throw Failure(Reason::Usage, message); }

struct Line {
    SecretBytes text;
    bool terminated = false;
};

/// Reads one line, one byte at a time: what follows the line belongs to somebody else. `ready` waits for the next
/// byte and returns false to give up; then the result is empty.
std::optional<Line> readLine(int fd, const std::function<bool()>& ready)
{
    Line line{SecretBytes(kMaxPassword + 1)}; // room for the \r of a \r\n
    std::size_t length = 0;
    while (ready()) {
        std::uint8_t byte = 0;
        const ssize_t got = ::read(fd, &byte, 1);
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            throwSystem("cannot read the password", errno);
        }
        if (got == 0 || byte == '\n') {
            line.terminated = got != 0;
            if (line.terminated && length > 0 && line.text[length - 1] == '\r')
                --length;
            line.text.truncate(length);
            if (length > kMaxPassword)
                failUsage("the password is longer than 1024 bytes");
            return line;
        }
        if (length == line.text.size())
            failUsage("the password is longer than 1024 bytes");
        line.text[length++] = byte;
    }
    return std::nullopt;
}

/// Switches the echo off as long as it exists, and back on in every situation in which somebody else gets to use the
/// terminal: at the end, on an error, on a fatal signal, and while the program is suspended.
class SilentTerminal {
public:
    SilentTerminal(int tty, const SignalGate& gate) : tty_(tty), gate_(gate)
    {
        sigemptyset(&jobControl_);
        sigaddset(&jobControl_, SIGCONT);
        struct sigaction current{};
        if (::sigaction(SIGTSTP, nullptr, &current) == 0 && current.sa_handler != SIG_IGN)
            sigaddset(&jobControl_, SIGTSTP);
        jobEvents_ = UniqueFd(::signalfd(-1, &jobControl_, SFD_NONBLOCK | SFD_CLOEXEC));
        if (!jobEvents_)
            throwSystem("cannot prepare for signals", errno);
        if (::tcgetattr(tty_, &original_) != 0)
            throwSystem("cannot examine the terminal", errno);
        ::sigprocmask(SIG_BLOCK, &jobControl_, &maskBefore_);
        try {
            silence();
        } catch (...) {
            ::sigprocmask(SIG_SETMASK, &maskBefore_, nullptr);
            throw;
        }
    }

    ~SilentTerminal()
    {
        restore();
        ::sigprocmask(SIG_SETMASK, &maskBefore_, nullptr);
    }

    SilentTerminal(const SilentTerminal&) = delete;
    SilentTerminal& operator=(const SilentTerminal&) = delete;

    /// Waits for a key press. Returns false if the program was suspended or continued in the meantime; then the
    /// question has to be asked again.
    bool waitForInput()
    {
        for (;;) {
            pollfd entries[3] = {
                {tty_, POLLIN, 0}, {gate_.interrupt().fd(), POLLIN, 0}, {jobEvents_.get(), POLLIN, 0}};
            if (::poll(entries, 3, -1) < 0) {
                if (errno == EINTR)
                    continue;
                throwSystem("cannot wait for the terminal", errno);
            }
            gate_.interrupt().check();
            if (entries[2].revents != 0) {
                handleJobControl();
                return false;
            }
            if (entries[0].revents != 0)
                return true;
        }
    }

private:
    void silence()
    {
        becomeForeground();
        termios silent = original_;
        silent.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHOE | ECHOK | ECHONL);
        silent.c_lflag |= ICANON | ISIG;
        // Flushing drops what was typed before the question: it was meant for another program.
        if (::tcsetattr(tty_, TCSAFLUSH, &silent) != 0)
            throwSystem("cannot switch off the echo of the terminal", errno);
        silent_ = true;
    }

    void restore()
    {
        if (!silent_)
            return;
        // A process in the background is stopped for changing the terminal, unless it blocks this signal.
        sigset_t ttou;
        sigset_t before;
        sigemptyset(&ttou);
        sigaddset(&ttou, SIGTTOU);
        ::sigprocmask(SIG_BLOCK, &ttou, &before);
        ::tcsetattr(tty_, TCSAFLUSH, &original_);
        ::sigprocmask(SIG_SETMASK, &before, nullptr);
        silent_ = false;
    }

    /// Reads all waiting job control signals; true if there was one with this number.
    bool consume(int number)
    {
        bool seen = false;
        signalfd_siginfo info{};
        while (::read(jobEvents_.get(), &info, sizeof info) == static_cast<ssize_t>(sizeof info))
            seen = seen || info.ssi_signo == static_cast<std::uint32_t>(number);
        return seen;
    }

    void handleJobControl()
    {
        if (consume(SIGTSTP)) {
            restore();
            sigset_t tstp;
            sigemptyset(&tstp);
            sigaddset(&tstp, SIGTSTP);
            ::sigprocmask(SIG_UNBLOCK, &tstp, nullptr);
            ::raise(SIGTSTP); // returns when somebody continues the program
            ::sigprocmask(SIG_BLOCK, &tstp, nullptr);
            consume(SIGCONT);
            gate_.interrupt().check();
        }
        silence();
    }

    /// A job in the background stops here until it is brought to the front, like any program that wants the terminal.
    /// Fatal signals act at once while it waits; the terminal is in its original state then.
    void becomeForeground()
    {
        while (::tcgetpgrp(tty_) != ::getpgrp()) {
            restore();
            const SignalGate::Open open(gate_);
            ::raise(SIGTTOU);
            if (!consume(SIGCONT))
                throw Failure(Reason::System, "the terminal is in use by another job, so the password cannot be asked");
        }
    }

    int tty_;
    const SignalGate& gate_;
    UniqueFd jobEvents_;
    sigset_t jobControl_;
    sigset_t maskBefore_;
    termios original_{};
    bool silent_ = false;
};

void show(int tty, const std::string& text)
{
    // If standard error goes elsewhere, the question still has to reach the person at the terminal.
    const int target = ::isatty(STDERR_FILENO) == 1 ? STDERR_FILENO : tty;
    for (std::size_t done = 0; done < text.size();) {
        const ssize_t written = ::write(target, text.data() + done, text.size() - done);
        if (written <= 0 && errno != EINTR)
            throwSystem("cannot write to the terminal", errno);
        done += written > 0 ? static_cast<std::size_t>(written) : 0;
    }
}

Line askTerminal(int tty, const std::string& prompt, SilentTerminal& terminal)
{
    for (;;) {
        show(tty, prompt);
        std::optional<Line> line;
        try {
            line = readLine(tty, [&] { return terminal.waitForInput(); });
        } catch (const Failure&) {
            try {
                show(tty, "\n"); // the message gets a line of its own
            } catch (const Failure&) { // the first one tells more, for example that the terminal is gone
            }
            throw;
        }
        show(tty, "\n");
        if (line)
            return std::move(*line);
    }
}

void requireUsable(const Line& line, bool allowEmpty)
{
    if (line.text.size() == 0 && !allowEmpty)
        failUsage(line.terminated ? "the password is empty" : "no password was given");
}

SecretBytes readFromTerminal(const PasswordRequest& request, const SignalGate& gate)
{
    UniqueFd tty(::open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC));
    if (!tty)
        failUsage("there is no terminal to ask for the password; use --password-file or --password-fd");
    SilentTerminal terminal(tty.get(), gate);
    Line line = askTerminal(tty.get(), request.prompt, terminal);
    requireUsable(line, request.allowEmpty);
    if (request.confirm) {
        const Line repeated = askTerminal(tty.get(), "Repeat the password: ", terminal);
        if (line.text.size() != repeated.text.size() || !sameBytes(line.text, repeated.text))
            failUsage("the two passwords are different");
    }
    return std::move(line.text);
}

SecretBytes readFromDescriptor(int fd, const PasswordRequest& request, const SignalGate& gate)
{
    if (::isatty(fd) == 1) // it would show what is typed
        failUsage("the source of the password is a terminal; leave out --password-file and --password-fd to be asked "
                  "without echo");
    const Interrupt interrupt = gate.interrupt();
    auto line = readLine(fd, [&] {
        pollfd entries[2] = {{fd, POLLIN, 0}, {interrupt.fd(), POLLIN, 0}};
        while (::poll(entries, 2, -1) < 0)
            if (errno != EINTR)
                throwSystem("cannot wait for the password", errno);
        interrupt.check();
        return true;
    });
    requireUsable(*line, request.allowEmpty);
    return std::move(line->text);
}

} // namespace

SecretBytes readPassword(const PasswordRequest& request, const SignalGate& gate, Console& console)
{
    if (request.descriptor)
        return readFromDescriptor(*request.descriptor, request, gate);
    if (!request.file)
        return readFromTerminal(request, gate);

    const std::string shown = "\"" + printable(*request.file) + "\"";
    // Without O_NONBLOCK, a named pipe would block here, out of reach for signals.
    const UniqueFd fd(::open(request.file->c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
    struct stat status{};
    if (!fd || ::fstat(fd.get(), &status) != 0)
        throwSystem("cannot open the password file " + shown, errno);
    if (S_ISREG(status.st_mode) && (status.st_mode & (S_IRGRP | S_IROTH)) != 0)
        console.warning("other users can read the password file " + shown + "; chmod 600 would prevent that");
    return readFromDescriptor(fd.get(), request, gate);
}

} // namespace filelock::app
