#include "program.hpp"

#include <fcntl.h>
#include <linux/capability.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace filelock::test {
namespace {

struct Pipe {
    UniqueFd read;
    UniqueFd write;
};

/// In the child: makes `fd` available under `number` in the program that is started next.
void place(int fd, int number)
{
    if (fd == number)
        ::fcntl(fd, F_SETFD, 0); // dup2 would leave the descriptor as it is, marked to be closed
    else
        ::dup2(fd, number);
}

Pipe makePipe()
{
    int fds[2];
    if (::pipe2(fds, O_CLOEXEC) != 0)
        throw std::runtime_error("pipe");
    return {UniqueFd(fds[0]), UniqueFd(fds[1])};
}

} // namespace

bool eventually(const std::function<bool()>& condition)
{
    using namespace std::chrono_literals;
    const auto giveUp = std::chrono::steady_clock::now() + 60s;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > giveUp) {
            ADD_FAILURE() << "waited in vain";
            return false;
        }
        std::this_thread::sleep_for(2ms);
    }
    return true;
}

void obeyPermissions()
{
    ::prctl(PR_CAPBSET_DROP, CAP_DAC_OVERRIDE);
    ::prctl(PR_CAPBSET_DROP, CAP_DAC_READ_SEARCH);
}

void limitFileSize(rlim_t bytes)
{
    const rlimit limit{bytes, bytes};
    ::setrlimit(RLIMIT_FSIZE, &limit);
}

Running::Running(const std::vector<std::string>& arguments, const RunOptions& options)
{
    constexpr int kPasswordFd = 9;
    Pipe output = makePipe();
    Pipe error = makePipe();
    Pipe password = makePipe();
    std::vector<std::string> all{FILELOCK_PROGRAM};
    all.insert(all.end(), arguments.begin(), arguments.end());
    if (options.password) {
        all.push_back("--password-fd=" + std::to_string(kPasswordFd));
        if (::write(password.write.get(), options.password->data(), options.password->size()) !=
            static_cast<ssize_t>(options.password->size()))
            throw std::runtime_error("password pipe");
    }
    std::vector<char*> argv;
    for (std::string& argument : all)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    pid_ = ::fork();
    if (pid_ < 0)
        throw std::runtime_error("fork");
    if (pid_ == 0) {
        // Whoever started the tests may ignore some signals; the program would respect that.
        for (int number = 1; number <= SIGRTMAX; ++number)
            ::signal(number, SIG_DFL);
        place(options.input >= 0 ? options.input : ::open("/dev/null", O_RDONLY), STDIN_FILENO);
        place(output.write.get(), STDOUT_FILENO);
        place(error.write.get(), STDERR_FILENO);
        if (options.password)
            place(password.read.get(), kPasswordFd);
        else
            ::setsid(); // without a password there must not be a terminal to ask either
        if (!options.directory.empty() && ::chdir(options.directory.c_str()) != 0)
            ::_exit(126);
        if (options.inChild)
            options.inChild();
        ::execv(argv[0], argv.data());
        ::_exit(127);
    }
    output_ = std::move(output.read);
    error_ = std::move(error.read);
}

Running::~Running()
{
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        ::waitpid(pid_, nullptr, 0);
    }
}

void Running::signal(int number) const { ::kill(pid_, number); }

bool Running::readSome(int timeoutMilliseconds)
{
    pollfd entries[2] = {{output_.get(), POLLIN, 0}, {error_.get(), POLLIN, 0}};
    if (::poll(entries, 2, timeoutMilliseconds) < 0 && errno != EINTR)
        throw std::runtime_error("poll");
    const auto take = [](UniqueFd& fd, short events, std::string& into) {
        char block[4096];
        if (!fd || events == 0)
            return;
        const ssize_t got = ::read(fd.get(), block, sizeof block);
        if (got > 0)
            into.append(block, static_cast<std::size_t>(got));
        else
            fd.reset();
    };
    take(output_, entries[0].revents, outputs_);
    take(error_, entries[1].revents, errors_);
    return output_ || error_;
}

bool Running::waitForMessage(const std::string& text)
{
    while (errors_.find(text) == std::string::npos)
        if (!readSome(1000) && errors_.find(text) == std::string::npos)
            return false;
    return true;
}

Result Running::finish()
{
    while (readSome(1000)) {
    }
    int status = 0;
    rusage usage{};
    if (::wait4(pid_, &status, 0, &usage) != pid_)
        throw std::runtime_error("wait4");
    pid_ = -1;
    Result result;
    result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    result.signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    result.output = outputs_;
    result.errors = errors_;
    result.maxMemoryKiB = usage.ru_maxrss;
    return result;
}

Result run(const std::vector<std::string>& arguments, const RunOptions& options)
{
    return Running(arguments, options).finish();
}

} // namespace filelock::test
