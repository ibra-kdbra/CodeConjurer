// Helpers for the tests that run programs.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace support {

namespace fs = std::filesystem;

// A new directory that is removed at the end of the test.
class TemporaryDirectory {
public:
    TemporaryDirectory();
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    ~TemporaryDirectory();

    const fs::path& path() const { return path_; }
    fs::path operator/(const std::string& name) const { return path_ / name; }

private:
    fs::path path_;
};

struct Result {
    int status = -1;  // exit status, or 128 + signal
    std::string output;
    std::string errors;
};

struct Surroundings {
    fs::path directory = "";                            // empty: the current one
    std::map<std::string, std::string> variables = {};  // added to the environment of the test
    std::vector<std::string> without = {};              // variables that are removed
    std::string input = "";
    int file_size_limit = -1;                           // bytes, like ulimit -f
    int umask = 022;
};

// Runs a program (looked up in PATH) and waits for its end.
Result run(const std::vector<std::string>& command, const Surroundings& setup = {});

// Runs cgen without the settings file and without the git settings of the user who runs the
// tests: HOME is an empty directory, and git has a name and an address.
Result run_cgen(std::vector<std::string> arguments, Surroundings setup);
std::map<std::string, std::string> clean_environment();

// A program with a pseudo terminal as standard input and standard error.
class TerminalSession {
public:
    TerminalSession(std::vector<std::string> command, const Surroundings& setup);
    TerminalSession(const TerminalSession&) = delete;
    TerminalSession& operator=(const TerminalSession&) = delete;
    ~TerminalSession();

    // Waits until this text has appeared after the last text that was waited for. Returns
    // everything between them. Fails the test after 20 seconds.
    std::string wait_for(const std::string& text);
    void type(const std::string& keys);
    // Waits for the end. The rest of the output is in screen() and in output().
    int wait_for_end();

    const std::string& screen() const { return screen_; }  // questions and messages
    std::string output();                                  // standard output
    bool settings_are_intact() const;                      // of the terminal

private:
    bool read_more(int milliseconds);

    int terminal_ = -1;
    int keep_open_ = -1;  // the side of the program, so that the settings can be read at the end
    int output_ = -1;
    pid_t process_ = -1;
    std::string screen_;
    std::string settings_before_;
    std::size_t position_ = 0;
    int status_ = -1;
};

std::string read_file(const fs::path& path);
void write_file(const fs::path& path, const std::string& content);

// Everything below a directory: path, and type with contents. Two equal results mean that
// nothing has changed.
std::map<std::string, std::string> snapshot(const fs::path& directory);
std::vector<std::string> files_below(const fs::path& directory);

bool has_program(const std::string& name);

}  // namespace support
