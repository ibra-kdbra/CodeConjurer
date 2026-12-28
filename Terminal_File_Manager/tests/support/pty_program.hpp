// Runs a program in a pseudo-terminal and shows its output on a VirtualTerminal. As under a shell, the program is not
// the leader of its session, so Ctrl-Z works and a lost terminal has to be noticed by the program itself.
#pragma once

#include <sys/types.h>
#include <termios.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "support/virtual_terminal.hpp"

namespace test {

struct ProgramSetup {
    std::vector<std::string> arguments;                // the first one is the path of the program
    std::map<std::string, std::string> environment;    // complete: nothing else is passed on
    std::string directory;                             // where the program starts; empty: here
    int rows = 24;
    int columns = 80;
    bool shell_takes_over = false;  // a stopped program goes to the background, as under an interactive shell
};

class PtyProgram {
public:
    explicit PtyProgram(const ProgramSetup& setup);
    ~PtyProgram();
    PtyProgram(const PtyProgram&) = delete;
    PtyProgram& operator=(const PtyProgram&) = delete;

    void send(const std::string& bytes);
    void resize(int rows, int columns);
    void signal(int number);
    void hang_up();  // the terminal disappears

    // Reads until the condition holds. False if it does not within the time.
    bool wait_for(const std::function<bool(const VirtualTerminal&)>& condition, int milliseconds = 10000);
    bool wait_for_text(const std::string& text, int milliseconds = 10000);
    // Reads for this time, whatever arrives.
    void read_for(int milliseconds);

    // The exit status; 128 and the number of the signal if one ended the program; nothing if it still runs.
    std::optional<int> wait_for_end(int milliseconds = 10000);
    // The same without reading meanwhile, like a terminal behind a connection that is broken.
    std::optional<int> wait_for_end_without_reading(int milliseconds);
    // Waits, without reading, until the program has written as much as the terminal takes.
    bool wait_until_full(int milliseconds = 10000);
    // True if the program is stopped as by Ctrl-Z.
    bool wait_for_stop(int milliseconds = 10000);

    bool settings_are_restored() const;
    bool settings_are_raw() const;

    pid_t pid() const { return pid_; }
    VirtualTerminal& screen() { return screen_; }

private:
    bool read_once(int milliseconds);
    std::optional<int> wait_for_end(int milliseconds, bool reading);

    pid_t pid_ = -1;     // the program
    pid_t leader_ = -1;  // its parent, in the place of a shell
    int master_ = -1;
    termios before_{};
    std::optional<int> status_;
    bool shell_takes_over_ = false;
    VirtualTerminal screen_;
};

// Runs a program without a terminal, with both outputs caught.
struct Output {
    int status = -1;
    std::string out;
    std::string err;
};
Output run(const ProgramSetup& setup, const std::string& input = {});

}  // namespace test
