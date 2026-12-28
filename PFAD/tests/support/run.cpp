#include "support/run.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace testing_support {

namespace {

using Clock = std::chrono::steady_clock;

void openAs(const std::string& path, int number) {
    const int descriptor = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (descriptor < 0) _exit(99);
    dup2(descriptor, number);
    close(descriptor);
}

std::vector<pid_t> children() {
    std::vector<pid_t> out;
    std::ifstream file("/proc/self/task/" + std::to_string(getpid()) + "/children");
    for (pid_t pid = 0; file >> pid;) out.push_back(pid);
    return out;
}

int statusOf(int status) { return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); }

}  // namespace

RunResult run(const std::vector<std::string>& command, const RunSettings& settings) {
    // Processes that lose their parent come to the test, which can then count them.
    prctl(PR_SET_CHILD_SUBREAPER, 1);
    std::signal(SIGPIPE, SIG_IGN);
    int in[2];
    int out[2];
    int err[2];
    if (pipe2(in, O_CLOEXEC) != 0 || pipe2(out, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0)
        throw std::runtime_error("pipe2 failed");
    std::vector<char*> arguments;
    for (const std::string& word : command) arguments.push_back(const_cast<char*>(word.c_str()));
    arguments.push_back(nullptr);

    const pid_t pid = fork();
    if (pid == 0) {
        std::signal(SIGPIPE, SIG_DFL);
        if (settings.ownGroup) setpgid(0, 0);
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        if (!settings.outputFile.empty()) openAs(settings.outputFile, 1);
        if (!settings.errorFile.empty()) openAs(settings.errorFile, 2);
        if (!settings.directory.empty() && chdir(settings.directory.c_str()) != 0) _exit(98);
        for (const auto& [name, value] : settings.environment) setenv(name.c_str(), value.c_str(), 1);
        for (const int descriptor : settings.closedDescriptors) close(descriptor);
        execvp(arguments[0], arguments.data());
        _exit(97);
    }
    close(in[0]);
    close(out[1]);
    close(err[1]);
    if (pid < 0) throw std::runtime_error("fork failed");
    if (write(in[1], settings.input.data(), settings.input.size()) < 0 && errno != EPIPE)
        throw std::runtime_error("the input could not be written");
    close(in[1]);

    RunResult result;
    std::thread accompanying;
    if (settings.whileRunning) accompanying = std::thread(settings.whileRunning, pid);
    const auto deadline = Clock::now() + std::chrono::seconds(settings.seconds);
    pollfd sources[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
    std::string* targets[2] = {&result.out, &result.err};
    bool ended = false;
    auto lastWords = Clock::time_point::max();
    while (sources[0].fd >= 0 || sources[1].fd >= 0 || !ended) {
        poll(sources, 2, ended ? 20 : 50);
        for (int i = 0; i < 2; ++i) {
            if (sources[i].fd < 0 || !sources[i].revents) continue;
            char buffer[65536];
            const ssize_t count = read(sources[i].fd, buffer, sizeof buffer);
            if (count > 0) {
                targets[i]->append(buffer, static_cast<std::size_t>(count));
            } else {
                sources[i].fd = -1;
            }
        }
        int status = 0;
        if (!ended && waitpid(pid, &status, WNOHANG) == pid) {
            ended = true;
            result.status = statusOf(status);
            // Somebody who is left can still hold the pipes open.
            lastWords = Clock::now() + std::chrono::seconds(10);
        }
        if (!ended && Clock::now() > deadline) {
            result.timedOut = true;
            kill(pid, SIGKILL);
        }
        if (Clock::now() > lastWords) break;
    }
    close(out[0]);
    close(err[0]);
    if (accompanying.joinable()) accompanying.join();

    const auto patience = Clock::now() + std::chrono::seconds(5);
    for (;;) {
        while (waitpid(-1, nullptr, WNOHANG) > 0) {}
        const auto left = children();
        if (left.empty()) break;
        if (Clock::now() > patience) {
            result.leftProcesses = static_cast<int>(left.size());
            for (const pid_t child : left) kill(child, SIGKILL);
            for (const pid_t child : left) waitpid(child, nullptr, __WALL);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return result;
}

Workspace::Workspace() {
    std::string pattern = (std::filesystem::temp_directory_path() / "calltrace-test-XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("no temporary directory");
    path_ = std::filesystem::canonical(pattern).string();
}

Workspace::~Workspace() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

void Workspace::write(const std::string& name, const std::string& text) const {
    const std::filesystem::path target = path(name);
    std::filesystem::create_directories(target.parent_path());
    std::ofstream(target, std::ios::binary) << text;
}

std::string Workspace::read(const std::string& name) const {
    std::ifstream file(path(name), std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) out.push_back(line);
    return out;
}

std::string withoutAddresses(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        if (text.compare(i, 2, "0x") == 0) {
            const std::size_t end = std::min(text.find_first_not_of("0123456789abcdef", i + 2), text.size());
            if (end - i - 2 >= 6) {
                out += "ADDR";
                i = end;
                continue;
            }
        }
        out += text[i++];
    }
    return out;
}

bool waitUntil(const std::function<bool()>& condition, int seconds) {
    const auto deadline = Clock::now() + std::chrono::seconds(seconds);
    while (!condition()) {
        if (Clock::now() > deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

}  // namespace testing_support
