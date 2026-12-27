// Runs the finished program as a user would: with arguments, descriptors, a terminal, limits and signals.
#pragma once

#include "support.hpp"

#include <sys/resource.h>
#include <sys/types.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace filelock::test {

struct RunOptions {
    std::optional<std::string> password = "correct horse battery\n"; // delivered through --password-fd
    std::string directory;                                           // working directory
    int input = -1;                                                  // standard input; /dev/null if negative
    std::function<void()> inChild;                                   // called just before the program starts
};

struct Result {
    int exitCode = -1; // -1 if a signal ended the program
    int signal = 0;
    std::string output;
    std::string errors;
    long maxMemoryKiB = 0;
};

/// The program while it is running. Its messages are collected all the time.
class Running {
public:
    Running(const std::vector<std::string>& arguments, const RunOptions& options);
    ~Running();
    Running(const Running&) = delete;
    Running& operator=(const Running&) = delete;

    pid_t pid() const { return pid_; }
    void signal(int number) const;
    /// Returns once standard error contains `text`; false if the program ended before.
    bool waitForMessage(const std::string& text);
    const std::string& errors() const { return errors_; }
    Result finish();

private:
    bool readSome(int timeoutMilliseconds);

    pid_t pid_ = -1;
    UniqueFd output_;
    UniqueFd error_;
    std::string outputs_;
    std::string errors_;
};

Result run(const std::vector<std::string>& arguments, const RunOptions& options = {});

/// Polls until `condition` holds. Gives up, and fails the test, after a time that only a broken program needs.
bool eventually(const std::function<bool()>& condition);

/// In the child: give up root's right to ignore file permissions, so that tests of permissions mean something.
void obeyPermissions();
void limitFileSize(rlim_t bytes);

} // namespace filelock::test
