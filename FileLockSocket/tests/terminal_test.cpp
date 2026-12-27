// The password prompt, on a real pseudo-terminal and under a small stand-in for a shell with job control.
#include "program.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <stdexcept>

namespace filelock::test {
namespace {

struct Event {
    enum Kind : int { Stopped, Exited, Killed } kind;
    int value; // signal or exit code
};

/// Starts the program as the foreground job of a new session. The session's leader waits for the job like a shell:
/// when the job stops, it takes the terminal back, reports, and continues the job when it is told to.
class Session {
public:
    /// `typedAhead` is in the terminal before the program starts.
    Session(std::vector<std::string> arguments, const std::string& directory, const std::string& errorFile = {},
            const std::string& typedAhead = {})
    {
        master_ = UniqueFd(::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC));
        if (!master_ || ::grantpt(master_.get()) != 0 || ::unlockpt(master_.get()) != 0)
            throw std::runtime_error("pseudo-terminal");
        const std::string slave = ::ptsname(master_.get());
        int events[2];
        int commands[2];
        if (::pipe2(events, O_CLOEXEC) != 0 || ::pipe2(commands, O_CLOEXEC) != 0)
            throw std::runtime_error("pipe");
        arguments.insert(arguments.begin(), FILELOCK_PROGRAM);
        std::vector<char*> argv;
        for (std::string& argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);
        type(typedAhead);
        leader_ = ::fork();
        if (leader_ == 0)
            lead(slave.c_str(), argv.data(), directory.c_str(), errorFile.c_str(), events[1], commands[0]);
        events_ = UniqueFd(events[0]);
        commands_ = UniqueFd(commands[1]);
        ::close(events[1]);
        ::close(commands[0]);
    }

    ~Session()
    {
        commands_.reset(); // the leader kills the job and ends
        master_.reset();
        ::waitpid(leader_, nullptr, 0);
    }

    bool echo() const
    {
        termios state{};
        EXPECT_EQ(::tcgetattr(master_.get(), &state), 0);
        return (state.c_lflag & ECHO) != 0;
    }

    /// What a shell does when a job has left the terminal in a strange state.
    void switchEchoOn() const
    {
        termios state{};
        ::tcgetattr(master_.get(), &state);
        state.c_lflag |= ECHO;
        ::tcsetattr(master_.get(), TCSANOW, &state);
    }

    void type(const std::string& text) const
    {
        ASSERT_EQ(::write(master_.get(), text.data(), text.size()), static_cast<ssize_t>(text.size()));
    }

    /// Waits until the screen shows `text`, not counting what earlier calls have found.
    bool see(const std::string& text)
    {
        while (screen_.find(text, seen_) == std::string::npos) {
            pollfd entry{master_.get(), POLLIN, 0};
            char block[1024];
            if (::poll(&entry, 1, 30'000) <= 0)
                return false;
            const ssize_t got = ::read(master_.get(), block, sizeof block);
            if (got <= 0)
                return false;
            screen_.append(block, static_cast<std::size_t>(got));
        }
        seen_ = screen_.find(text, seen_) + text.size();
        return true;
    }

    Event next()
    {
        Event event{Event::Killed, -1};
        // Keep reading the screen: a full terminal would block the program.
        for (;;) {
            pollfd entries[2] = {{events_.get(), POLLIN, 0}, {master_.get(), POLLIN, 0}};
            if (::poll(entries, 2, 30'000) <= 0) {
                ADD_FAILURE() << "nothing happens; the screen shows: " << screen_;
                return event;
            }
            if ((entries[1].revents & POLLIN) != 0) {
                char block[1024];
                const ssize_t got = ::read(master_.get(), block, sizeof block);
                screen_.append(block, static_cast<std::size_t>(std::max<ssize_t>(got, 0)));
                continue;
            }
            if (entries[0].revents == 0)
                continue;
            EXPECT_EQ(::read(events_.get(), &event, sizeof event), static_cast<ssize_t>(sizeof event));
            return event;
        }
    }

    void continueInForeground() const { command('f'); }
    void continueInBackground() const { command('b'); }
    void signalJob(int number) const
    {
        command('k');
        command(static_cast<char>(number));
    }
    const std::string& screen() const { return screen_; }

private:
    void command(char c) const { ASSERT_EQ(::write(commands_.get(), &c, 1), 1); }

    [[noreturn]] static void lead(const char* slave, char** argv, const char* directory, const char* errorFile, int events,
                                  int commands)
    {
        ::setsid();
        const int tty = ::open(slave, O_RDWR); // becomes the controlling terminal
        ::signal(SIGTTOU, SIG_IGN);
        for (int number = 1; number <= SIGRTMAX; ++number)
            if (number != SIGTTOU)
                ::signal(number, SIG_DFL);
        const pid_t job = ::fork();
        if (job == 0) {
            ::setpgid(0, 0);
            ::tcsetpgrp(tty, ::getpgrp());
            ::signal(SIGTTOU, SIG_DFL);
            for (const int fd : {0, 1, 2})
                ::dup2(tty, fd);
            if (*errorFile != '\0')
                ::dup2(::open(errorFile, O_WRONLY | O_CREAT | O_TRUNC, 0600), 2);
            if (::chdir(directory) == 0)
                ::execv(argv[0], argv);
            ::_exit(127);
        }
        ::signal(SIGHUP, SIG_IGN);
        ::setpgid(job, job);
        bool stopped = false;
        for (;;) {
            // Commands and changes of the job arrive in any order, so look for both in turn.
            int status = 0;
            const pid_t changed = ::waitpid(job, &status, WUNTRACED | WNOHANG);
            if (changed == job) {
                ::tcsetpgrp(tty, ::getpgrp());
                stopped = WIFSTOPPED(status);
                const Event event{stopped ? Event::Stopped : WIFEXITED(status) ? Event::Exited : Event::Killed,
                                  stopped ? WSTOPSIG(status) : WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status)};
                const ssize_t written = ::write(events, &event, sizeof event);
                if (!stopped || written < 0)
                    ::_exit(0);
            }
            pollfd entry{commands, POLLIN, 0};
            if (::poll(&entry, 1, 5) <= 0)
                continue;
            char c = 0;
            if (::read(commands, &c, 1) <= 0) {
                ::kill(-job, SIGKILL);
                ::_exit(0);
            }
            if (c == 'k') {
                if (::read(commands, &c, 1) == 1)
                    ::kill(job, c);
                continue;
            }
            if (c == 'f')
                ::tcsetpgrp(tty, job);
            ::kill(-job, SIGCONT);
        }
    }

    UniqueFd master_;
    UniqueFd events_;
    UniqueFd commands_;
    pid_t leader_ = -1;
    std::string screen_;
    std::size_t seen_ = 0;
};

const std::vector<std::string> kEncrypt{"encrypt", "f", "--kdf-cost", "14"};

struct Prompt : testing::Test {
    Prompt() { writeFile(dir / "f", bytesOf("content")); }
    void expectNothingWritten() const { EXPECT_EQ(dir.names(), std::set<std::string>{"f"}); }
    TempDir dir;
};

TEST_F(Prompt, AsksTwiceWithoutEcho)
{
    Session session(kEncrypt, dir.path());
    ASSERT_TRUE(session.see("Password for \"f.fls\": "));
    EXPECT_FALSE(session.echo());
    session.type("two words \n");
    ASSERT_TRUE(session.see("Repeat the password: "));
    EXPECT_FALSE(session.echo());
    session.type("two words \n");
    const Event end = session.next();
    EXPECT_EQ(end.kind, Event::Exited);
    EXPECT_EQ(end.value, 0);
    EXPECT_TRUE(session.echo());
    EXPECT_EQ(session.screen().find("two"), std::string::npos) << session.screen();

    Session reading({"decrypt", "f.fls", "-o", "g"}, dir.path());
    ASSERT_TRUE(reading.see("Password for \"f.fls\": "));
    reading.type("two words \n");
    EXPECT_EQ(reading.next().value, 0);
    EXPECT_EQ(textOf(readFile(dir / "g")), "content");
    EXPECT_EQ(reading.screen().find("Repeat"), std::string::npos);
}

TEST_F(Prompt, DifferentAnswersEmptyAnswerAndEndOfInput)
{
    {
        Session session(kEncrypt, dir.path());
        ASSERT_TRUE(session.see("Password"));
        session.type("one\n");
        ASSERT_TRUE(session.see("Repeat"));
        session.type("two\n");
        ASSERT_TRUE(session.see("the two passwords are different"));
        EXPECT_EQ(session.next().value, 2);
        EXPECT_TRUE(session.echo());
    }
    for (const char* answer : {"\n", "\x04"}) {
        Session session(kEncrypt, dir.path());
        ASSERT_TRUE(session.see("Password"));
        session.type(answer);
        EXPECT_EQ(session.next().value, 2);
        EXPECT_TRUE(session.echo());
    }
    expectNothingWritten();
}

TEST_F(Prompt, WhatWasTypedBeforeTheQuestionIsNoAnswer)
{
    Session session(kEncrypt, dir.path(), {}, "meant for another program\n");
    ASSERT_TRUE(session.see("Password"));
    session.type("one\n");
    ASSERT_TRUE(session.see("Repeat"));
    session.type("one\n");
    EXPECT_EQ(session.next().value, 0) << session.screen();
}

TEST_F(Prompt, TooLongAnswer)
{
    Session session(kEncrypt, dir.path());
    ASSERT_TRUE(session.see("Password"));
    session.type(std::string(1100, 'q') + "\n");
    ASSERT_TRUE(session.see("\r\nfilelock: the password is longer than 1024 bytes")) << "on a line of its own";
    EXPECT_EQ(session.next().value, 2);
    EXPECT_TRUE(session.echo());
    EXPECT_EQ(session.screen().find("qq"), std::string::npos);
    expectNothingWritten();
}

TEST_F(Prompt, ReachesTheTerminalWhenErrorsGoToAFile)
{
    Session session(kEncrypt, dir.path(), dir / "errors");
    ASSERT_TRUE(session.see("Password for"));
    session.type("p\n");
    ASSERT_TRUE(session.see("Repeat"));
    session.type("p\n");
    EXPECT_EQ(session.next().value, 0);
}

TEST_F(Prompt, FatalSignalsRestoreTheTerminal)
{
    for (const int number : {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGUSR1, SIGALRM, SIGXCPU, SIGRTMIN}) {
        Session session(kEncrypt, dir.path());
        ASSERT_TRUE(session.see("Password"));
        session.type("half a pass"); // no line end
        EXPECT_FALSE(session.echo());
        // The first two as keys, Ctrl-C and Ctrl-\, the others as signals.
        if (number == SIGINT)
            session.type("\x03");
        else if (number == SIGQUIT)
            session.type("\x1c");
        else
            session.signalJob(number);
        const Event end = session.next();
        EXPECT_EQ(end.kind, Event::Killed);
        EXPECT_EQ(end.value, number);
        EXPECT_TRUE(session.echo()) << number;
        expectNothingWritten();
    }
}

TEST_F(Prompt, TerminalIsNotReadLikeAFile)
{
    for (const auto& source : {std::vector<std::string>{"--password-fd", "0"},
                               std::vector<std::string>{"--password-file", "/dev/tty"}}) {
        std::vector<std::string> arguments = kEncrypt;
        arguments.insert(arguments.end(), source.begin(), source.end());
        Session session(arguments, dir.path());
        ASSERT_TRUE(session.see("the source of the password is a terminal"));
        EXPECT_EQ(session.next().value, 2);
    }
    expectNothingWritten();
}

TEST_F(Prompt, SuspendAndContinue)
{
    Session session(kEncrypt, dir.path());
    ASSERT_TRUE(session.see("Password"));
    for (int round = 0; round < 3; ++round) {
        session.type("abc\x1a"); // Ctrl-Z
        const Event stop = session.next();
        ASSERT_EQ(stop.kind, Event::Stopped);
        EXPECT_EQ(stop.value, SIGTSTP);
        EXPECT_TRUE(session.echo()) << "whoever uses the terminal now must see what is typed";
        session.continueInForeground();
        ASSERT_TRUE(session.see("Password for")) << "the question is asked again";
        EXPECT_FALSE(session.echo());
    }
    session.type("p\n");
    ASSERT_TRUE(session.see("Repeat"));
    session.type("p\n");
    EXPECT_EQ(session.next().value, 0);
    EXPECT_TRUE(session.echo());
}

TEST_F(Prompt, ContinuedAfterAStopItCouldNotSee)
{
    Session session(kEncrypt, dir.path());
    ASSERT_TRUE(session.see("Password"));
    session.signalJob(SIGSTOP);
    EXPECT_EQ(session.next().value, SIGSTOP);
    session.switchEchoOn();
    session.continueInForeground();
    ASSERT_TRUE(session.see("Password for"));
    EXPECT_FALSE(session.echo());
    session.type("\x03");
    EXPECT_EQ(session.next().value, SIGINT);
    EXPECT_TRUE(session.echo());
}

TEST_F(Prompt, InTheBackgroundItStopsAndCanBeKilled)
{
    Session session(kEncrypt, dir.path());
    ASSERT_TRUE(session.see("Password"));
    session.type("\x1a");
    EXPECT_EQ(session.next().value, SIGTSTP);
    session.continueInBackground();
    const Event stop = session.next();
    EXPECT_EQ(stop.kind, Event::Stopped);
    EXPECT_EQ(stop.value, SIGTTOU);
    EXPECT_TRUE(session.echo());
    session.signalJob(SIGTERM);
    session.continueInBackground();
    const Event end = session.next();
    EXPECT_EQ(end.kind, Event::Killed);
    EXPECT_EQ(end.value, SIGTERM);
    EXPECT_TRUE(session.echo());
    expectNothingWritten();
}

} // namespace
} // namespace filelock::test
