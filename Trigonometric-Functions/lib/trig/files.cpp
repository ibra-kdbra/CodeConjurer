#include "trig/files.hpp"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <system_error>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace trig {

namespace fs = std::filesystem;

namespace {

long processId() {
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<long>(getpid());
#endif
}

std::string reason(int code) { return std::generic_category().message(code); }

std::FILE* openForWriting(const fs::path& path, bool mustBeNew) {
#if defined(_WIN32)
    return _wfopen(path.c_str(), mustBeNew ? L"wbx" : L"wb");
#else
    return std::fopen(path.c_str(), mustBeNew ? "wbx" : "wb");
#endif
}

/// Follows links, also to a file that does not exist yet.
fs::path withoutLinks(fs::path path) {
    std::error_code ignored;
    for (int i = 0; i < 40 && fs::is_symlink(fs::symlink_status(path, ignored)); ++i) {
        const fs::path next = fs::read_symlink(path, ignored);
        if (ignored) break;
        path = path.parent_path() / next;  // an absolute one replaces the whole path
    }
    return path;
}

#if !defined(_WIN32)
// The name of the temporary file for the signal handler, which may only do very little.
char unfinished[4096];
volatile std::sig_atomic_t hasUnfinished = 0;

extern "C" void removeUnfinished(int signal) {
    if (hasUnfinished) unlink(unfinished);
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}
#endif

void remember([[maybe_unused]] const fs::path& temporary) {
#if !defined(_WIN32)
    hasUnfinished = 0;
    if (temporary.empty() || temporary.native().size() >= sizeof unfinished) return;
    std::memcpy(unfinished, temporary.c_str(), temporary.native().size() + 1);
    hasUnfinished = 1;
#endif
}

}  // namespace

void OutputFile::tidyUpWhenInterrupted() {
#if !defined(_WIN32)
    for (int signal : {SIGINT, SIGTERM, SIGHUP})
        if (std::signal(signal, removeUnfinished) == SIG_IGN) std::signal(signal, SIG_IGN);  // for example with nohup
#endif
}

OutputFile::OutputFile() : file_(stdout), standardOutput_(true) {
#if defined(_WIN32)
    _setmode(_fileno(stdout), _O_BINARY);
#endif
}

OutputFile::OutputFile(const fs::path& target) : target_(target) {
    static std::atomic<unsigned> counter{0};
    std::error_code problem;
    const fs::file_status status = fs::status(target, problem);
    if (status.type() == fs::file_type::none) {
        fail(problem.value());
        return;
    }
    if (fs::is_directory(status)) {
        error_ = "it is a directory";
        return;
    }
    if (fs::exists(status) && !fs::is_regular_file(status)) {
        file_ = openForWriting(target, false);
        if (!file_) fail(errno);
        return;
    }
    target_ = withoutLinks(target);  // a link stays a link: the file it leads to is replaced
    for (int attempt = 0; attempt < 100 && !file_; ++attempt) {
        // In the same directory, so that it only has to be renamed. The name does not depend on that of the target, which can be as long as
        // the system allows.
        temporary_ = target_.parent_path() / (".TrigonometricFunctions-" + std::to_string(processId()) + "-" + std::to_string(++counter) + ".new");
        file_ = openForWriting(temporary_, true);
        if (!file_ && errno != EEXIST) break;
    }
    if (!file_) {
        fail(errno);
        temporary_.clear();
        return;
    }
    remember(temporary_);
    if (fs::exists(status)) fs::permissions(temporary_, status.permissions() & fs::perms::all, problem);
}

OutputFile::~OutputFile() {
    if (file_ && !standardOutput_) std::fclose(file_);
    std::error_code ignored;
    if (!temporary_.empty()) fs::remove(temporary_, ignored);
    remember({});
}

void OutputFile::fail(int code) {
    if (code == EPIPE) readerGone_ = true;
    if (error_.empty()) error_ = reason(code);
}

void OutputFile::write(std::string_view data) {
    if (!file_ || !good() || data.empty()) return;
    if (std::fwrite(data.data(), 1, data.size(), file_) != data.size()) fail(errno);
}

bool OutputFile::commit(std::string& error) {
    if (file_) {
        if (std::fflush(file_) != 0) fail(errno);
#if !defined(_WIN32)
        // The new name must not reach the disk before the content.
        if (!temporary_.empty() && good() && fsync(fileno(file_)) != 0 && errno != EINVAL && errno != ENOTSUP) fail(errno);
#endif
        if (standardOutput_) {
#if !defined(_WIN32)
            // Some file systems report a full disk only when the file is closed. Closing a copy asks for that and leaves the original open.
            const int copy = dup(fileno(file_));
            if (copy >= 0 && close(copy) != 0) fail(errno);
#endif
        } else if (std::fclose(file_) != 0) {
            fail(errno);
        }
        file_ = nullptr;
    }
    if (good() && !temporary_.empty()) {
        std::error_code failed;
        fs::rename(temporary_, target_, failed);
        if (failed)
            error_ = failed.message();
        else
            temporary_.clear();
    }
    error = error_;
    return good();
}

fs::path OutputFile::reserveName(const std::string& stem, const std::string& ending, std::string& error) {
    for (int number = 1; number < 1000000; ++number) {
        const fs::path path = stem + std::to_string(number) + ending;
        if (std::FILE* file = openForWriting(path, true)) {
            std::fclose(file);
            return path;
        }
        if (errno != EEXIST) break;
    }
    error = reason(errno);
    return {};
}

}  // namespace trig
