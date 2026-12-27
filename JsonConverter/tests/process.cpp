#include "process.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <csignal>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace test {

namespace {

std::string text_from_start(int descriptor) {
    std::string text;
    char buffer[4096];
    ::lseek(descriptor, 0, SEEK_SET);
    for (ssize_t count = 0; (count = ::read(descriptor, buffer, sizeof buffer)) > 0;) {
        text.append(buffer, static_cast<std::size_t>(count));
    }
    return text;
}

// Files without a name for the three standard streams: unlike pipes they cannot fill up.
class Unnamed {
public:
    Unnamed() : file_(std::tmpfile()) { EXPECT_NE(file_, nullptr); }
    Unnamed(const Unnamed&) = delete;
    Unnamed& operator=(const Unnamed&) = delete;
    ~Unnamed() { std::fclose(file_); }
    int number() const { return ::fileno(file_); }

private:
    std::FILE* file_;
};

}  // namespace

Result run(const Process& process) {
    const Unnamed input;
    const Unnamed output;
    const Unnamed errors;
    EXPECT_EQ(::write(input.number(), process.input.data(), process.input.size()),
              static_cast<ssize_t>(process.input.size()));
    ::lseek(input.number(), 0, SEEK_SET);

    std::vector<char*> words;
    for (const std::string& word : process.words) {
        words.push_back(const_cast<char*>(word.c_str()));
    }
    words.push_back(nullptr);

    const pid_t child = ::fork();
    if (child == 0) {
        ::dup2(input.number(), STDIN_FILENO);
        ::dup2(output.number(), STDOUT_FILENO);
        ::dup2(process.errors_into_output ? output.number() : errors.number(), STDERR_FILENO);
        if (!process.directory.empty() && ::chdir(process.directory.c_str()) != 0) {
            ::_exit(126);
        }
        if (process.prepare && !process.prepare()) {
            ::_exit(77);
        }
        ::execvp(words[0], words.data());
        ::_exit(127);
    }

    int status = 0;
    while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    Result result;
    result.status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result.output = text_from_start(output.number());
    result.errors = text_from_start(errors.number());
    return result;
}

}  // namespace test
