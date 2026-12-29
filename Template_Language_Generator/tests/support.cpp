#include "support.hpp"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <poll.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <utmp.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace support {

namespace {

[[noreturn]] void start(const std::vector<std::string>& command, const Surroundings& setup) {
    for (const std::string& name : setup.without) {
        unsetenv(name.c_str());
    }
    for (const auto& [name, value] : setup.variables) {
        setenv(name.c_str(), value.c_str(), 1);
    }
    umask(static_cast<mode_t>(setup.umask));
    if (setup.file_size_limit >= 0) {
        const rlimit limit{static_cast<rlim_t>(setup.file_size_limit), static_cast<rlim_t>(setup.file_size_limit)};
        setrlimit(RLIMIT_FSIZE, &limit);
    }
    std::vector<char*> arguments;
    for (const std::string& argument : command) {
        arguments.push_back(const_cast<char*>(argument.c_str()));
    }
    arguments.push_back(nullptr);
    if (setup.directory.empty() || chdir(setup.directory.c_str()) == 0) {
        execvp(arguments[0], arguments.data());
    }
    _exit(127);
}

int wait_status(pid_t process) {
    int status = 0;
    while (waitpid(process, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

std::string terminal_settings(int terminal) {
    termios settings{};
    tcgetattr(terminal, &settings);
    std::string result = std::to_string(settings.c_iflag) + "," + std::to_string(settings.c_oflag) + "," +
                         std::to_string(settings.c_cflag) + "," + std::to_string(settings.c_lflag);
    for (const cc_t c : settings.c_cc) {
        result += "," + std::to_string(c);
    }
    return result;
}

}  // namespace

TemporaryDirectory::TemporaryDirectory() {
    std::string name = (fs::temp_directory_path() / "cgen-test-XXXXXX").string();
    if (mkdtemp(name.data()) == nullptr) {
        throw std::runtime_error("cannot create a temporary directory");
    }
    path_ = fs::canonical(name);
}

TemporaryDirectory::~TemporaryDirectory() {
    std::error_code error;
    for (auto entry = fs::recursive_directory_iterator(path_, error); entry != fs::recursive_directory_iterator();
         entry.increment(error)) {
        if (entry->is_directory(error) && !entry->is_symlink(error)) {
            fs::permissions(entry->path(), fs::perms::owner_all, fs::perm_options::add, error);
        }
    }
    fs::remove_all(path_, error);
}

Result run(const std::vector<std::string>& command, const Surroundings& setup) {
    // Files instead of pipes, so that a program that ends early or writes a lot cannot block.
    std::FILE* files[3] = {std::tmpfile(), std::tmpfile(), std::tmpfile()};
    std::fwrite(setup.input.data(), 1, setup.input.size(), files[0]);
    std::fflush(files[0]);
    std::rewind(files[0]);

    const pid_t process = fork();
    if (process == 0) {
        for (int i = 0; i < 3; ++i) {
            dup2(fileno(files[i]), i);
        }
        start(command, setup);
    }
    Result result;
    result.status = wait_status(process);
    std::string* targets[] = {nullptr, &result.output, &result.errors};
    for (int i = 0; i < 3; ++i) {
        if (targets[i] != nullptr) {
            std::rewind(files[i]);
            char buffer[4096];
            for (std::size_t count = 0; (count = std::fread(buffer, 1, sizeof buffer, files[i])) > 0;) {
                targets[i]->append(buffer, count);
            }
        }
        std::fclose(files[i]);
    }
    return result;
}

std::map<std::string, std::string> clean_environment() {
    static const TemporaryDirectory home;
    return {{"HOME", home.path().string()},
            {"GIT_CONFIG_NOSYSTEM", "1"},
            {"GIT_AUTHOR_NAME", "Test Person"},
            {"GIT_AUTHOR_EMAIL", "test@example.org"},
            {"GIT_COMMITTER_NAME", "Test Person"},
            {"GIT_COMMITTER_EMAIL", "test@example.org"}};
}

Result run_cgen(std::vector<std::string> arguments, Surroundings setup) {
    arguments.insert(arguments.begin(), CGEN_PROGRAM);
    for (const auto& [name, value] : clean_environment()) {
        setup.variables.emplace(name, value);
    }
    setup.without.insert(setup.without.end(), {"XDG_CONFIG_HOME", "SOURCE_DATE_EPOCH"});
    return run(arguments, setup);
}

TerminalSession::TerminalSession(std::vector<std::string> command, const Surroundings& setup) {
    Surroundings complete = setup;
    for (const auto& [name, value] : clean_environment()) {
        complete.variables.emplace(name, value);
    }
    complete.without.insert(complete.without.end(), {"XDG_CONFIG_HOME", "SOURCE_DATE_EPOCH"});
    command.insert(command.begin(), CGEN_PROGRAM);

    int output[2];
    if (openpty(&terminal_, &keep_open_, nullptr, nullptr, nullptr) != 0 || pipe(output) != 0) {
        throw std::runtime_error("cannot open a pseudo terminal");
    }
    for (const int descriptor : {terminal_, keep_open_, output[0]}) {
        fcntl(descriptor, F_SETFD, FD_CLOEXEC);
    }
    settings_before_ = terminal_settings(keep_open_);
    process_ = fork();
    if (process_ == 0) {
        login_tty(dup(keep_open_));  // makes it the controlling terminal, for Ctrl-C
        dup2(output[1], STDOUT_FILENO);
        close(output[1]);
        start(command, complete);
    }
    close(output[1]);
    output_ = output[0];
}

TerminalSession::~TerminalSession() {
    if (status_ < 0) {
        kill(process_, SIGKILL);
        waitpid(process_, nullptr, 0);
    }
    close(terminal_);
    close(keep_open_);
    close(output_);
}

bool TerminalSession::read_more(int milliseconds) {
    pollfd input{terminal_, POLLIN, 0};
    if (poll(&input, 1, milliseconds) <= 0) {
        return false;
    }
    char buffer[4096];
    const ssize_t count = read(terminal_, buffer, sizeof buffer);
    if (count > 0) {
        for (const char c : std::string(buffer, static_cast<std::size_t>(count))) {
            if (c != '\r') {
                screen_ += c;
            }
        }
    }
    return count > 0;
}

std::string TerminalSession::wait_for(const std::string& text) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    for (;;) {
        const std::size_t found = screen_.find(text, position_);
        if (found != std::string::npos) {
            const std::string before = screen_.substr(position_, found - position_);
            position_ = found + text.size();
            return before;
        }
        if (!read_more(100) && std::chrono::steady_clock::now() > end) {
            ADD_FAILURE() << "'" << text << "' did not appear. The screen:\n" << screen_;
            throw std::runtime_error("text did not appear");
        }
    }
}

void TerminalSession::type(const std::string& keys) {
    ASSERT_EQ(write(terminal_, keys.data(), keys.size()), static_cast<ssize_t>(keys.size()));
}

int TerminalSession::wait_for_end() {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (status_ < 0) {
        read_more(2);
        int status = 0;
        if (waitpid(process_, &status, WNOHANG) == process_) {
            status_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        } else if (std::chrono::steady_clock::now() > end) {
            ADD_FAILURE() << "the program does not end. The screen:\n" << screen_;
            throw std::runtime_error("the program does not end");
        }
    }
    while (read_more(0)) {
    }
    return status_;
}

std::string TerminalSession::output() {
    std::string result;
    char buffer[4096];
    for (ssize_t count = 0; (count = read(output_, buffer, sizeof buffer)) > 0;) {
        result.append(buffer, static_cast<std::size_t>(count));
    }
    return result;
}

bool TerminalSession::settings_are_intact() const { return terminal_settings(keep_open_) == settings_before_; }

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        ADD_FAILURE() << path << " cannot be read";
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_file(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << content;
}

std::map<std::string, std::string> snapshot(const fs::path& directory) {
    std::map<std::string, std::string> result;
    for (const auto& entry : fs::recursive_directory_iterator(directory)) {
        const std::string name = entry.path().lexically_relative(directory).string();
        if (entry.is_symlink()) {
            result[name] = "link to " + fs::read_symlink(entry.path()).string();
        } else if (entry.is_directory()) {
            result[name] = "directory";
        } else {
            result[name] = "file " + read_file(entry.path());
        }
    }
    return result;
}

std::vector<std::string> files_below(const fs::path& directory) {
    std::vector<std::string> result;
    for (const auto& [name, content] : snapshot(directory)) {
        if (content != "directory") {
            result.push_back(name);
        }
    }
    return result;
}

bool has_program(const std::string& name) {
    return run({"sh", "-c", "command -v \"$1\" >/dev/null", "sh", name}).status == 0;
}

}  // namespace support
