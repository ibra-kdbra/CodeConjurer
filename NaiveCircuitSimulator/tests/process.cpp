#include "process.hpp"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <thread>

namespace {

struct TemporaryFile {
    std::FILE* file = std::tmpfile();
    ~TemporaryFile() {
        if (file != nullptr) std::fclose(file);
    }
    int descriptor() const { return fileno(file); }
    std::string content() const {
        std::string text;
        char block[4096];
        off_t position = 0;
        ssize_t count = 0;
        while ((count = pread(descriptor(), block, sizeof block, position)) > 0) {
            text.append(block, static_cast<std::size_t>(count));
            position += count;
        }
        return text;
    }
};

}  // namespace

Outcome run_program(const std::string& program, const std::vector<std::string>& arguments, const RunSetup& setup) {
    TemporaryFile in;
    TemporaryFile out;
    TemporaryFile err;
    Outcome outcome;
    if (in.file == nullptr || out.file == nullptr || err.file == nullptr) {
        ADD_FAILURE() << "cannot create temporary files";
        return outcome;
    }
    std::fwrite(setup.input.data(), 1, setup.input.size(), in.file);
    std::fflush(in.file);
    std::rewind(in.file);

    int pipe_ends[2] = {-1, -1};
    if (setup.read_lines >= 0 && pipe(pipe_ends) != 0) {
        ADD_FAILURE() << "cannot create a pipe";
        return outcome;
    }

    std::vector<char*> argv;
    std::vector<std::string> copies = {program};
    copies.insert(copies.end(), arguments.begin(), arguments.end());
    for (std::string& argument : copies) argv.push_back(argument.data());
    argv.push_back(nullptr);

    std::map<std::string, std::string> variables;
    for (char** entry = environ; *entry != nullptr; ++entry) {
        const std::string text = *entry;
        const std::size_t name_length = text.find('=');
        if (name_length != std::string::npos) variables[text.substr(0, name_length)] = text.substr(name_length + 1);
    }
    for (const std::string& name : setup.without_variables) variables.erase(name);
    for (const auto& [name, value] : setup.variables) variables[name] = value;
    std::vector<std::string> environment;
    for (const auto& [name, value] : variables) environment.push_back(name + "=" + value);
    std::vector<char*> envp;
    for (std::string& entry : environment) envp.push_back(entry.data());
    envp.push_back(nullptr);

    const pid_t child = fork();
    if (child == 0) {
        dup2(in.descriptor(), STDIN_FILENO);
        int output = out.descriptor();
        if (setup.read_lines >= 0) output = pipe_ends[1];
        else if (!setup.output_path.empty()) output = open(setup.output_path.c_str(), O_WRONLY);
        dup2(output, STDOUT_FILENO);
        dup2(err.descriptor(), STDERR_FILENO);
        if (pipe_ends[0] >= 0) {
            close(pipe_ends[0]);
            close(pipe_ends[1]);
        }
        if (setup.close_output) close(STDOUT_FILENO);
        if (setup.largest_file >= 0) {
            const rlimit limit = {static_cast<rlim_t>(setup.largest_file), static_cast<rlim_t>(setup.largest_file)};
            setrlimit(RLIMIT_FSIZE, &limit);
        }
        signal(SIGXFSZ, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        execve(argv[0], argv.data(), envp.data());
        _exit(127);
    }
    if (setup.read_lines >= 0) {
        close(pipe_ends[1]);
        char c = 0;
        for (int lines = 0; lines < setup.read_lines && read(pipe_ends[0], &c, 1) == 1;) {
            outcome.out += c;
            if (c == '\n') ++lines;
        }
        close(pipe_ends[0]);
    }

    // Wait, but never forever: a program that hangs is a failure and not a stuck test run.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(100);
    bool interrupted = false;
    int status = 0;
    while (waitpid(child, &status, WNOHANG) == 0) {
        if (setup.interrupt_when && !interrupted && setup.interrupt_when()) {
            kill(child, SIGINT);
            interrupted = true;
        }
        if (std::chrono::steady_clock::now() > deadline) {
            ADD_FAILURE() << "the program does not end";
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (WIFEXITED(status)) outcome.code = WEXITSTATUS(status);
    if (WIFSIGNALED(status)) outcome.signal = WTERMSIG(status);
    if (setup.read_lines < 0) outcome.out = out.content();
    outcome.err = err.content();
    return outcome;
}
