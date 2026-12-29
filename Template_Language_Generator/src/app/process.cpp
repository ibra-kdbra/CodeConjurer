#include "app/process.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>

#include "app/descriptor.hpp"
#include "app/signals.hpp"
#include "core/errors.hpp"

namespace cgen {

namespace {

constexpr std::size_t max_output = 64 * 1024;  // more is read, but not kept

struct Pipe {
    Descriptor read_end;
    Descriptor write_end;

    Pipe() {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC) != 0) {
            throw Failure(std::string("cannot create a pipe: ") + std::strerror(errno));
        }
        read_end = Descriptor(ends[0]);
        write_end = Descriptor(ends[1]);
    }
};

std::vector<char*> pointers(const std::vector<std::string>& texts) {
    std::vector<char*> result;
    for (const std::string& text : texts) {
        result.push_back(const_cast<char*>(text.c_str()));
    }
    result.push_back(nullptr);
    return result;
}

// Ends a child that is still running when an exception leaves run_process.
class Child {
public:
    explicit Child(pid_t id) : id_(id) {}
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() {
        if (id_ > 0) {
            kill(-id_, SIGTERM);
            kill(id_, SIGTERM);  // if it has not yet made its own session
            wait();
        }
    }
    int wait() {
        int status = 0;
        while (waitpid(id_, &status, 0) < 0 && errno == EINTR) {
        }
        id_ = 0;
        return status;
    }

private:
    pid_t id_;
};

// Returns false at the end of the data.
bool read_some(int descriptor, std::string& target) {
    char buffer[4096];
    const ssize_t count = read(descriptor, buffer, sizeof buffer);
    if (count > 0 && target.size() < max_output) {
        target.append(buffer, static_cast<std::size_t>(count));
    }
    return count > 0 || (count < 0 && errno == EINTR);
}

}  // namespace

std::optional<std::string> find_program(const std::string& name) {
    const char* path = std::getenv("PATH");
    std::string directories = path != nullptr ? path : "/usr/bin:/bin";
    directories += ':';
    for (std::size_t begin = 0, end = 0; (end = directories.find(':', begin)) != std::string::npos; begin = end + 1) {
        const std::string candidate = directories.substr(begin, end - begin) + "/" + name;
        struct stat info {};
        if (candidate.front() == '/' && end > begin && stat(candidate.c_str(), &info) == 0 &&
            S_ISREG(info.st_mode) && access(candidate.c_str(), X_OK) == 0) {
            return candidate;
        }
    }
    return std::nullopt;
}

ProcessResult run_process(const std::string& program, const std::vector<std::string>& arguments,
                          int directory, const std::vector<std::string>& environment) {
    std::vector<std::string> command = {program};
    command.insert(command.end(), arguments.begin(), arguments.end());
    const std::vector<char*> command_pointers = pointers(command);
    const std::vector<char*> environment_pointers = pointers(environment);

    Pipe output;
    Pipe error_output;
    Pipe start_error;  // the child writes errno into it if it cannot start the program
    const Descriptor nothing(open("/dev/null", O_RDONLY | O_CLOEXEC));

    const pid_t id = fork();
    if (id < 0) {
        throw Failure("cannot start " + program + ": " + std::strerror(errno));
    }
    if (id == 0) {
        setsid();
        restore_signals_in_child();
        if (dup2(nothing.get(), STDIN_FILENO) >= 0 && dup2(output.write_end.get(), STDOUT_FILENO) >= 0 &&
            dup2(error_output.write_end.get(), STDERR_FILENO) >= 0 && fchdir(directory) == 0) {
            execve(program.c_str(), command_pointers.data(), environment_pointers.data());
        }
        const int error = errno;
        const ssize_t written = write(start_error.write_end.get(), &error, sizeof error);
        _exit(written == sizeof error ? 127 : 126);
    }

    Child child(id);
    output.write_end = Descriptor();
    error_output.write_end = Descriptor();
    start_error.write_end = Descriptor();

    ProcessResult result;
    pollfd descriptors[] = {{output.read_end.get(), POLLIN, 0}, {error_output.read_end.get(), POLLIN, 0}};
    std::string* targets[] = {&result.output, &result.error_output};
    while (descriptors[0].fd >= 0 || descriptors[1].fd >= 0) {
        wait_for(descriptors, 2);
        for (int i = 0; i < 2; ++i) {
            if (descriptors[i].fd >= 0 && descriptors[i].revents != 0 &&
                !read_some(descriptors[i].fd, *targets[i])) {
                descriptors[i].fd = -1;  // poll ignores it from now on
            }
        }
    }

    const int status = child.wait();
    int error = 0;
    if (read(start_error.read_end.get(), &error, sizeof error) == sizeof error) {
        throw Failure("cannot start " + program + ": " + std::strerror(error));
    }
    result.status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return result;
}

}  // namespace cgen
