#include "process.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace abidump::test {
namespace {

void check(bool good, const char* what) {
    if (!good) throw std::runtime_error(std::string("the test cannot start a program: ") + what);
}

struct Pipe {
    int ends[2] = {-1, -1};
    Pipe() { check(pipe2(ends, O_CLOEXEC) == 0, "pipe"); }
    ~Pipe() {
        close_end(0);
        close_end(1);
    }
    void close_end(int i) {
        if (ends[i] >= 0) close(ends[i]);
        ends[i] = -1;
    }
};

}  // namespace

std::string program_path() { return ABIDUMP_PROGRAM; }

bool with_sanitizer() {
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

RunResult run_program(const std::vector<std::string>& arguments, const RunOptions& options) {
    std::vector<std::string> command = {program_path()};
    command.insert(command.end(), arguments.begin(), arguments.end());
    return run_command(command, options);
}

RunResult run_command(const std::vector<std::string>& command, const RunOptions& options) {
    std::signal(SIGPIPE, SIG_IGN);  // the program may stop before it has read its input
    std::vector<char*> arguments;
    for (const std::string& argument : command) arguments.push_back(const_cast<char*>(argument.c_str()));
    arguments.push_back(nullptr);

    Pipe in, out, err;
    if (options.closed_output) out.close_end(0);
    const pid_t child = fork();
    check(child >= 0, "fork");
    if (child == 0) {
        std::signal(SIGPIPE, SIG_DFL);
        dup2(in.ends[0], 0);
        if (options.no_output) {
            close(1);
        } else if (!options.out_file.empty()) {
            const int file = open(options.out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (file < 0) _exit(126);
            dup2(file, 1);
        } else {
            dup2(out.ends[1], 1);
        }
        dup2(err.ends[1], 2);
        const rlimit time = {options.processor_seconds, options.processor_seconds + 1};
        setrlimit(RLIMIT_CPU, &time);
        const rlimit core = {0, 0};
        setrlimit(RLIMIT_CORE, &core);
        if (!options.folder.empty() && chdir(options.folder.c_str()) != 0) _exit(126);
        execvp(arguments[0], arguments.data());
        _exit(127);
    }
    in.close_end(0);
    out.close_end(1);
    err.close_end(1);

    RunResult result;
    std::size_t written = 0;
    if (options.input.empty()) in.close_end(1);
    if (in.ends[1] >= 0) fcntl(in.ends[1], F_SETFL, O_NONBLOCK);
    while (in.ends[1] >= 0 || out.ends[0] >= 0 || err.ends[0] >= 0) {
        pollfd waits[3] = {{in.ends[1], POLLOUT, 0}, {out.ends[0], POLLIN, 0}, {err.ends[0], POLLIN, 0}};
        if (poll(waits, 3, -1) < 0 && errno != EINTR) break;
        if (waits[0].revents != 0) {
            const ssize_t count = write(in.ends[1], options.input.data() + written, options.input.size() - written);
            if (count > 0) written += static_cast<std::size_t>(count);
            if ((count < 0 && errno != EAGAIN) || written == options.input.size()) in.close_end(1);
        }
        for (int i = 1; i <= 2; ++i) {
            if (waits[i].revents == 0) continue;
            Pipe& source = i == 1 ? out : err;
            char buffer[65536];
            const ssize_t count = read(source.ends[0], buffer, sizeof buffer);
            if (count > 0) {
                (i == 1 ? result.out : result.err).append(buffer, static_cast<std::size_t>(count));
            } else if (count == 0 || errno != EINTR) {
                source.close_end(0);
            }
        }
    }
    int status = 0;
    rusage usage{};
    while (wait4(child, &status, 0, &usage) < 0 && errno == EINTR) {
    }
    if (WIFEXITED(status)) result.status = WEXITSTATUS(status);
    if (WIFSIGNALED(status)) result.signal = WTERMSIG(status);
    const auto seconds = [](const timeval& time) { return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) / 1e6; };
    result.seconds = seconds(usage.ru_utime) + seconds(usage.ru_stime);
    result.memory = usage.ru_maxrss;
    return result;
}

TemporaryFolder::TemporaryFolder() {
    std::string name = (std::filesystem::temp_directory_path() / "abidump-test-XXXXXX").string();
    check(mkdtemp(name.data()) != nullptr, "mkdtemp");
    path_ = name;
}

TemporaryFolder::~TemporaryFolder() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

std::string TemporaryFolder::write(const std::string& name, const std::vector<unsigned char>& bytes) const {
    return write(name, std::string(bytes.begin(), bytes.end()));
}

std::string TemporaryFolder::write(const std::string& name, const std::string& text) const {
    std::ofstream file(path(name), std::ios::binary);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file) throw std::runtime_error("cannot write " + path(name));
    return path(name);
}

std::vector<unsigned char> read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace abidump::test
