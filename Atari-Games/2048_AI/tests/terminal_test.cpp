// The program in a pseudo terminal: keys, Ctrl-C, Ctrl-Z, and the settings of the terminal before and after.
#include <gtest/gtest.h>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

const char* program_path = nullptr;

using Clock = std::chrono::steady_clock;
constexpr auto patience = std::chrono::seconds(20);

class Session {
public:
    explicit Session(std::vector<std::string> arguments)
    {
        master_ = posix_openpt(O_RDWR | O_NOCTTY);
        if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0)
            throw std::runtime_error("no pseudo terminal");
        const std::string name = ptsname(master_);
        slave_ = open(name.c_str(), O_RDWR | O_NOCTTY);
        const winsize size = {24, 80, 0, 0};
        ioctl(slave_, TIOCSWINSZ, &size);
        tcgetattr(slave_, &before_);
        arguments.insert(arguments.begin(), program_path);
        process_ = fork();
        if (process_ == 0) {
            setsid();
            ioctl(slave_, TIOCSCTTY, 0);
            for (int file = 0; file < 3; ++file)
                dup2(slave_, file);
            // A job of its own below this process, like in a shell: the leader of a session cannot be suspended.
            const pid_t job = fork();
            if (job == 0) {
                setpgid(0, 0);
                signal(SIGTTOU, SIG_IGN);
                tcsetpgrp(0, getpid());
                signal(SIGTTOU, SIG_DFL);
                std::vector<char*> words;
                for (std::string& argument : arguments)
                    words.push_back(argument.data());
                words.push_back(nullptr);
                execv(program_path, words.data());
                _exit(127);
            }
            signal(SIGINT, SIG_IGN);
            signal(SIGTTOU, SIG_IGN);
            int status = 0;
            for (;;) {
                waitpid(job, &status, WUNTRACED);
                if (!WIFSTOPPED(status))
                    break;
                tcsetpgrp(0, getpid()); // like a shell; without it, reading from the terminal fails
                const char text[] = "[suspended]";
                if (write(1, text, sizeof text - 1) < 0)
                    _exit(126);
                char byte;
                while (read(0, &byte, 1) == 1 && byte != 'f') {
                }
                tcsetpgrp(0, job);
                kill(-job, SIGCONT);
            }
            _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
        }
    }
    ~Session()
    {
        if (process_ > 0) {
            kill(process_, SIGKILL);
            close(master_); // the job gets SIGHUP
            waitpid(process_, nullptr, 0);
        } else {
            close(master_);
        }
        close(slave_);
    }

    void type(const std::string& keys)
    {
        seen_ = output_.size();
        ASSERT_EQ(write(master_, keys.data(), keys.size()), static_cast<ssize_t>(keys.size()));
    }

    /// Waits until the text appears in what was written after the last type().
    bool shows(const std::string& text)
    {
        const auto limit = Clock::now() + patience;
        while (output_.find(text, seen_) == std::string::npos) {
            if (Clock::now() > limit || !read_some())
                return output_.find(text, seen_) != std::string::npos;
        }
        return true;
    }

    int wait_for_end()
    {
        const auto limit = Clock::now() + patience;
        int status = 0;
        while (waitpid(process_, &status, WNOHANG) == 0) {
            if (Clock::now() > limit)
                return -1;
            read_some();
        }
        process_ = -1;
        while (read_some()) {
        }
        return WIFEXITED(status) ? WEXITSTATUS(status) : -2;
    }

    bool terminal_is_as_before() const
    {
        termios now;
        tcgetattr(slave_, &now);
        return now.c_lflag == before_.c_lflag && now.c_iflag == before_.c_iflag && now.c_oflag == before_.c_oflag
               && std::memcmp(now.c_cc, before_.c_cc, sizeof now.c_cc) == 0;
    }

    void resize(unsigned short columns, unsigned short rows = 24)
    {
        seen_ = output_.size();
        const winsize size = {rows, columns, 0, 0};
        ioctl(master_, TIOCSWINSZ, &size);
    }

    std::string after(const std::string& text) const
    {
        const std::size_t place = output_.rfind(text);
        return place == std::string::npos ? "" : output_.substr(place + text.size());
    }
    const std::string& output() const { return output_; }
    std::size_t count(const std::string& text) const
    {
        std::size_t found = 0;
        for (std::size_t at = 0; (at = output_.find(text, at)) != std::string::npos; ++at)
            ++found;
        return found;
    }
    void read_for(std::chrono::milliseconds time)
    {
        for (const auto limit = Clock::now() + time; Clock::now() < limit;)
            read_some();
    }

private:
    /// False if nothing came for a while.
    bool read_some()
    {
        pollfd input = {master_, POLLIN, 0};
        if (poll(&input, 1, process_ < 0 ? 50 : 20) <= 0)
            return process_ > 0;
        char bytes[4096];
        const ssize_t count = read(master_, bytes, sizeof bytes);
        if (count <= 0)
            return false;
        output_.append(bytes, static_cast<std::size_t>(count));
        return true;
    }

    int master_ = -1, slave_ = -1;
    pid_t process_ = -1;
    termios before_ = {};
    std::string output_;
    std::size_t seen_ = 0;
};

const std::string second_screen = "\033[?1049h", first_screen = "\033[?1049l";

} // namespace

TEST(Terminal, APersonPlays)
{
    Session session({"play", "--seed", "1", "--player", "ordered"});
    ASSERT_TRUE(session.shows("0 points, 0 moves"));
    ASSERT_TRUE(session.shows("q end"));
    EXPECT_EQ(session.count("\033[37m") + session.count("\033[97m"), 0u) << "invisible in a white window";
    session.type("\033[A"); // one of two directions is always possible at the beginning
    session.type("\033[B");
    ASSERT_TRUE(session.shows("move"));
    session.type("h");
    EXPECT_TRUE(session.shows("ordered would move "));
    session.type("uuuu");
    EXPECT_TRUE(session.shows("this is the beginning of the game"));
    session.type("\033");
    session.type("[");
    session.type("D"); // an arrow key in single bytes
    session.type("\033[C");
    EXPECT_TRUE(session.shows(" 1 move") || session.shows(" 2 moves"));
    session.resize(100);
    EXPECT_TRUE(session.shows("q end")) << "drawn again for the new window";
    session.type("n");
    EXPECT_TRUE(session.shows("0 points, 0 moves"));
    session.type("q");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_TRUE(session.terminal_is_as_before());
    EXPECT_NE(session.after(first_screen).find("0 points, 0 moves"), std::string::npos)
        << "the result stays on the usual screen";
}

TEST(Terminal, ControlC)
{
    Session session({"play"});
    ASSERT_TRUE(session.shows("q end"));
    session.type("\003");
    EXPECT_EQ(session.wait_for_end(), 130);
    EXPECT_TRUE(session.terminal_is_as_before());
    EXPECT_NE(session.after(first_screen), "");
}

TEST(Terminal, ControlCDuringLongAdvice)
{
    Session session({"play", "--player", "montecarlo:trials=1000000"});
    ASSERT_TRUE(session.shows("q end"));
    session.type("h");
    session.type("\003");
    EXPECT_EQ(session.wait_for_end(), 130);
    EXPECT_TRUE(session.terminal_is_as_before());
}

TEST(Terminal, ControlBackslash)
{
    Session session({"play"});
    ASSERT_TRUE(session.shows("q end"));
    session.type("\034");
    EXPECT_EQ(session.wait_for_end(), 131);
    EXPECT_TRUE(session.terminal_is_as_before());
    EXPECT_NE(session.after(first_screen), "");
}

TEST(Terminal, ControlCTwice)
{
    // The second one can arrive at any moment, also before the program has left the second screen.
    for (int wait = 0; wait < 32; wait += 4) {
        Session session({"play", "--player", "randomtrials:depth=2,trials=1000000"});
        ASSERT_TRUE(session.shows("q end"));
        session.type("h");
        session.read_for(std::chrono::milliseconds(20));
        session.type("\003");
        session.read_for(std::chrono::milliseconds(wait));
        session.type("\003");
        EXPECT_EQ(session.wait_for_end(), 130);
        EXPECT_TRUE(session.terminal_is_as_before()) << wait;
        EXPECT_GE(session.count(first_screen), 1u) << wait;
    }
}

TEST(Terminal, SmallWindows)
{
    Session session({"play", "--seed", "7", "--player", "ordered"});
    ASSERT_TRUE(session.shows("q end"));
    session.type("h");
    ASSERT_TRUE(session.shows("would move"));
    session.resize(80, 10);
    EXPECT_TRUE(session.shows("The window is too small."));
    session.resize(20, 24);
    EXPECT_TRUE(session.shows("The window is too"));
    session.resize(80, 12);
    EXPECT_TRUE(session.shows("q end"));
    session.type("h");
    ASSERT_TRUE(session.shows("ordered would move "));
    session.read_for(std::chrono::milliseconds(50));
    const std::string last = session.after("\033[H");
    EXPECT_EQ(std::count(last.begin(), last.end(), '\n'), 11) << "one more would move the picture up";
    session.type("q");
    EXPECT_EQ(session.wait_for_end(), 0);
}

TEST(Terminal, SuspendAndGoOn)
{
    Session session({"play", "--seed", "2"});
    ASSERT_TRUE(session.shows("q end"));
    session.type("\032");
    ASSERT_TRUE(session.shows("[suspended]"));
    EXPECT_TRUE(session.terminal_is_as_before());
    EXPECT_NE(session.after(first_screen).find("[suspended]"), std::string::npos);
    session.type("f\n");
    ASSERT_TRUE(session.shows(second_screen));
    ASSERT_TRUE(session.shows("q end")) << "the board is drawn again";
    session.read_for(std::chrono::milliseconds(300));
    EXPECT_EQ(session.count(second_screen), 2u) << "asking for it twice would lose the place of the cursor";
    session.type("q");
    EXPECT_EQ(session.wait_for_end(), 0);
    EXPECT_TRUE(session.terminal_is_as_before());
}

TEST(Terminal, Watching)
{
    Session quick({"watch", "--player", "ordered", "--delay", "0", "--seed", "5"});
    EXPECT_EQ(quick.wait_for_end(), 0);
    EXPECT_NE(quick.after(first_screen).find(" points, "), std::string::npos);
    EXPECT_TRUE(quick.terminal_is_as_before());

    Session slow({"watch", "--player", "ordered", "--delay", "60000"});
    ASSERT_TRUE(slow.shows("q end"));
    slow.type("xq");
    EXPECT_EQ(slow.wait_for_end(), 0);
    EXPECT_NE(slow.after(first_screen).find("not finished"), std::string::npos);
}

TEST(Terminal, OtherKeysDoNotStopTheGame)
{
    Session session({"watch", "--player", "ordered", "--delay", "100", "--seed", "5"});
    ASSERT_TRUE(session.shows("q end"));
    for (int i = 0; i < 40; ++i) { // a key that is held down for one second
        session.type("x");
        session.read_for(std::chrono::milliseconds(25));
    }
    EXPECT_NE(session.output().find(" 3 moves"), std::string::npos);
    session.type("q");
    EXPECT_EQ(session.wait_for_end(), 0);
}

TEST(Terminal, EvaluateEndsEarly)
{
    std::string directory = (std::filesystem::temp_directory_path() / "ai2048-terminal-XXXXXX").string();
    ASSERT_NE(mkdtemp(directory.data()), nullptr);
    const std::string table = directory + "/table.csv";
    Session session({"evaluate", "--player", "random", "--games", "100000000", "--csv", table});
    ASSERT_TRUE(session.shows(" of 100000000 games")) << "the progress on standard error";
    session.type("\003");
    EXPECT_EQ(session.wait_for_end(), 130);
    EXPECT_NE(session.output().find("(incomplete: "), std::string::npos);
    std::error_code error;
    EXPECT_GT(std::filesystem::file_size(table, error), 200u) << "the finished games are in the table";
    std::filesystem::remove_all(directory);
}

int main(int count, char** arguments)
{
    testing::InitGoogleTest(&count, arguments);
    if (count != 2) {
        std::fputs("usage: terminal_test PROGRAM\n", stderr);
        return 2;
    }
    program_path = arguments[1];
    return RUN_ALL_TESTS();
}
