// Runs programs and keeps files for the tests.
#pragma once

#include <functional>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace testing_support {

struct RunSettings {
    std::string directory;
    std::string input;
    int seconds = 60;  // after that everything is killed and the result says so
    std::vector<std::pair<std::string, std::string>> environment;  // in addition to that of the test
    std::vector<int> closedDescriptors;
    std::string outputFile;  // instead of `out`
    std::string errorFile;   // instead of `err`
    bool ownGroup = false;   // like a job that is started by a shell
    std::function<void(pid_t)> whileRunning;
};

struct RunResult {
    int status = -1;  // as in a shell
    std::string out;
    std::string err;
    bool timedOut = false;
    int leftProcesses = 0;  // still alive a few seconds after the end
};

RunResult run(const std::vector<std::string>& command, const RunSettings& settings = {});

// A directory that disappears with the object.
class Workspace {
public:
    Workspace();
    ~Workspace();
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    const std::string& path() const { return path_; }
    std::string path(const std::string& name) const { return path_ + "/" + name; }
    void write(const std::string& name, const std::string& text) const;
    std::string read(const std::string& name) const;

private:
    std::string path_;
};

std::vector<std::string> lines(const std::string& text);
// Replaces every address of the form 0x7f… by ADDR.
std::string withoutAddresses(const std::string& text);
bool waitUntil(const std::function<bool()>& condition, int seconds = 20);

}  // namespace testing_support
