#include "files.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstring>
#include <filesystem>

namespace app {

namespace {

constexpr std::size_t block_size = std::size_t{1} << 16;

// The temporary file to be removed when a signal ends the program. The handler may only use plain memory.
std::array<char, PATH_MAX> unfinished_path;
std::atomic<bool> has_unfinished{false};
static_assert(std::atomic<bool>::is_always_lock_free, "a signal handler may only touch lock-free atomics");

extern "C" void on_signal(int signal) {
    if (has_unfinished.load()) unlink(unfinished_path.data());
    raise(signal);  // the default action, because of SA_RESETHAND
}

void remember(const std::string& path) {
    has_unfinished = false;
    if (path.empty() || path.size() >= unfinished_path.size()) return;
    std::memcpy(unfinished_path.data(), path.c_str(), path.size() + 1);
    has_unfinished = true;
}

std::string reason_text(int reason) { return std::strerror(reason); }

// A symbolic link stays a link; the file behind it is replaced, or created if there is none yet. stat() has made sure
// that the links do not form a circle.
std::string behind_links(const std::string& path) {
    std::filesystem::path target = path;
    std::error_code problem;
    while (std::filesystem::is_symlink(std::filesystem::symlink_status(target, problem))) {
        const std::filesystem::path next = std::filesystem::read_symlink(target, problem);
        if (problem) break;
        target = target.parent_path() / next;  // `next` alone if it is absolute
    }
    return target.string();
}

}  // namespace

void install_signal_handlers() {
    struct sigaction action = {};
    sigemptyset(&action.sa_mask);
    action.sa_handler = on_signal;
    action.sa_flags = static_cast<int>(SA_RESETHAND);
    for (const int signal : {SIGINT, SIGTERM, SIGHUP}) {
        struct sigaction previous = {};
        if (sigaction(signal, nullptr, &previous) == 0 && previous.sa_handler != SIG_IGN) sigaction(signal, &action, nullptr);
    }
    action.sa_handler = SIG_IGN;
    action.sa_flags = 0;
    sigaction(SIGPIPE, &action, nullptr);
    sigaction(SIGXFSZ, &action, nullptr);
}

std::string read_input(const std::string& path, std::size_t most) {
    const bool standard = path == "-";
    const std::string name = standard ? "standard input" : "'" + path + "'";
    const int descriptor = standard ? STDIN_FILENO : open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) throw FileError("cannot open " + name + ": " + reason_text(errno));
    std::string text;
    int failure = 0;
    while (text.size() <= most) {
        const std::size_t before = text.size();
        text.resize(before + std::min(block_size, most + 1 - before));
        const ssize_t count = read(descriptor, text.data() + before, text.size() - before);
        text.resize(before + static_cast<std::size_t>(std::max<ssize_t>(count, 0)));
        if (count == 0) break;
        if (count < 0 && errno != EINTR) {
            failure = errno;
            break;
        }
    }
    if (!standard) close(descriptor);
    if (failure != 0) throw FileError("cannot read " + name + ": " + reason_text(failure));
    return text;
}

Output::Output(const std::string& path) : name_(path.empty() ? "standard output" : "'" + path + "'") {
    buffer_.reserve(block_size);
    if (path.empty()) {
        descriptor_ = STDOUT_FILENO;
        return;
    }
    owned_ = true;
    struct stat info = {};
    const bool exists = stat(path.c_str(), &info) == 0;
    if (!exists && errno != ENOENT) throw FileError("cannot create " + name_ + ": " + reason_text(errno));
    if (exists && !S_ISREG(info.st_mode)) {
        // A device or a pipe cannot be replaced by a new file.
        descriptor_ = open(path.c_str(), O_WRONLY | O_CLOEXEC);
        if (descriptor_ < 0) throw FileError("cannot open " + name_ + ": " + reason_text(errno));
        return;
    }
    if (exists && access(path.c_str(), W_OK) != 0) throw FileError("cannot write to " + name_ + ": " + reason_text(errno));
    target_ = behind_links(path);
    // Not derived from the name of the target, which may be as long as names can be.
    const std::string folder = target_.substr(0, target_.rfind('/') + 1);
    for (int attempt = 0; attempt < 100; ++attempt) {
        temporary_ = folder + ".nodewise-" + std::to_string(getpid()) + "-" + std::to_string(attempt);
        descriptor_ = open(temporary_.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (descriptor_ >= 0 || errno != EEXIST) break;
    }
    if (descriptor_ < 0) {
        const int reason = errno;
        temporary_.clear();
        throw FileError("cannot create " + name_ + ": " + reason_text(reason));
    }
    remember(temporary_);
    if (exists && fchmod(descriptor_, info.st_mode & 07777) != 0) {
        // The new file keeps the usual permissions then, which is no reason to give up.
    }
}

Output::~Output() {
    if (owned_ && descriptor_ >= 0) close(descriptor_);
    if (!temporary_.empty()) {
        unlink(temporary_.c_str());
        remember("");
    }
}

void Output::fail(int reason) const { throw FileError("cannot write to " + name_ + ": " + reason_text(reason)); }

void Output::write(std::string_view text) {
    buffer_ += text;
    if (buffer_.size() >= block_size) flush();
}

void Output::flush() {
    std::size_t written = 0;
    while (written < buffer_.size()) {
        const ssize_t count = ::write(descriptor_, buffer_.data() + written, buffer_.size() - written);
        if (count >= 0) {
            written += static_cast<std::size_t>(count);
        } else if (errno != EINTR) {
            const int reason = errno;
            buffer_.clear();
            fail(reason);
        }
    }
    buffer_.clear();
}

void Output::finish() {
    flush();
    if (!owned_) return;
    const int descriptor = descriptor_;
    descriptor_ = -1;
    if (close(descriptor) != 0) fail(errno);
    if (temporary_.empty()) return;
    if (std::rename(temporary_.c_str(), target_.c_str()) != 0) fail(errno);
    temporary_.clear();
    remember("");
}

}  // namespace app
