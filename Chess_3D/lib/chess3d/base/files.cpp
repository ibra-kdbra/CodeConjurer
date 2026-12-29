#include "chess3d/base/files.hpp"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <process.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace base {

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

/// A directory from the environment. The specification of these variables says that relative paths have to be ignored.
fs::path directoryFrom(const char* variable) {
    const char* value = std::getenv(variable);
    if (!value || !*value) return {};
    fs::path path(value);
    return path.is_absolute() ? path : fs::path{};
}

fs::path userDirectory(const char* variable, const char* belowHome, const std::string& name) {
#if defined(_WIN32)
    (void)variable;
    (void)belowHome;
    const fs::path base = directoryFrom("APPDATA");
#else
    fs::path base = directoryFrom(variable);
    if (base.empty()) {
        base = directoryFrom("HOME");
        if (!base.empty()) base /= belowHome;
    }
#endif
    return base.empty() ? fs::path{} : base / name;
}

}  // namespace

OutputFile::OutputFile(const fs::path& target) : target_(target) {
    static std::atomic<unsigned> counter{0};
    std::error_code ignored;
    const fs::file_status status = fs::status(target, ignored);
    if (fs::is_directory(status)) {
        error_ = "it is a directory";
        return;
    }
    if (fs::exists(status) && !fs::is_regular_file(status)) {
        file_ = openForWriting(target, false);
        if (!file_) fail(errno);
        return;
    }
    if (fs::exists(status)) {
        // A link stays a link: the file it leads to is replaced.
        const fs::path real = fs::canonical(target, ignored);
        if (!ignored) target_ = real;
    }
    for (int attempt = 0; attempt < 100 && !file_; ++attempt) {
        temporary_ = target_;
        temporary_ += ".new-" + std::to_string(processId()) + "-" + std::to_string(++counter);
        file_ = openForWriting(temporary_, true);
        if (!file_ && errno != EEXIST) break;
    }
    if (!file_) {
        fail(errno);
        temporary_.clear();
    }
}

OutputFile::~OutputFile() {
    if (file_) std::fclose(file_);
    std::error_code ignored;
    if (!temporary_.empty()) fs::remove(temporary_, ignored);
}

void OutputFile::fail(int code) {
    if (error_.empty()) error_ = reason(code);
}

void OutputFile::write(std::string_view data) {
    if (!file_ || !error_.empty() || data.empty()) return;
    if (std::fwrite(data.data(), 1, data.size(), file_) != data.size()) fail(errno);
}

bool OutputFile::commit(std::string& error) {
    if (file_) {
        if (std::fflush(file_) != 0) fail(errno);
#if !defined(_WIN32)
        // The new name must not reach the disk before the content.
        if (!temporary_.empty() && error_.empty() && fsync(fileno(file_)) != 0 && errno != EINVAL && errno != ENOTSUP) fail(errno);
#endif
        if (std::fclose(file_) != 0) fail(errno);
        file_ = nullptr;
    }
    if (error_.empty() && !temporary_.empty()) {
        std::error_code failed;
        fs::rename(temporary_, target_, failed);
        if (failed)
            error_ = failed.message();
        else
            temporary_.clear();
    }
    error = error_;
    return error_.empty();
}

bool writeFile(const fs::path& target, std::string_view data, std::string& error) {
    OutputFile file(target);
    file.write(data);
    return file.commit(error);
}

std::optional<std::string> readFile(const fs::path& path, std::size_t limit, std::string& error) {
    std::error_code failed;
    const fs::file_status status = fs::status(path, failed);
    if (failed) {
        error = failed.message();
        return std::nullopt;
    }
    if (!fs::is_regular_file(status)) {
        error = "it is not a regular file";
        return std::nullopt;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = reason(errno);
        return std::nullopt;
    }
    std::string content;
    char block[4096];
    while (stream.read(block, sizeof block), stream.gcount() > 0) {
        content.append(block, static_cast<std::size_t>(stream.gcount()));
        if (content.size() > limit) {
            error = "it is larger than " + std::to_string(limit) + " bytes";
            return std::nullopt;
        }
    }
    if (stream.bad()) {
        error = "it cannot be read";
        return std::nullopt;
    }
    return content;
}

fs::path setAside(const fs::path& path) {
    for (int n = 1; n < 1000; ++n) {
        fs::path other = path;
        other += ".damaged-" + std::to_string(n);
        std::error_code failed;
        if (fs::exists(fs::symlink_status(other, failed))) continue;
        fs::rename(path, other, failed);
        return failed ? fs::path{} : other;
    }
    return {};
}

#if defined(_WIN32)

FileLock::FileLock(FileLock&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }

bool FileLock::take(const fs::path& path) {
    release();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    handle_ = file;
    return true;
}

bool FileLock::held() const { return handle_ != nullptr; }

void FileLock::release() {
    if (handle_) CloseHandle(handle_);
    handle_ = nullptr;
}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
}

#else

FileLock::FileLock(FileLock&& other) noexcept : descriptor_(other.descriptor_) { other.descriptor_ = -1; }

bool FileLock::take(const fs::path& path) {
    release();
    const int descriptor = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (descriptor < 0) return false;
    if (flock(descriptor, LOCK_EX | LOCK_NB) != 0) {
        close(descriptor);
        return false;
    }
    descriptor_ = descriptor;
    return true;
}

bool FileLock::held() const { return descriptor_ >= 0; }

void FileLock::release() {
    if (descriptor_ >= 0) close(descriptor_);
    descriptor_ = -1;
}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
    std::swap(descriptor_, other.descriptor_);
    return *this;
}

#endif

FileLock::~FileLock() { release(); }

fs::path configDirectory(const std::string& name) { return userDirectory("XDG_CONFIG_HOME", ".config", name); }
fs::path stateDirectory(const std::string& name) { return userDirectory("XDG_STATE_HOME", ".local/state", name); }

std::string today() {
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
#if defined(_WIN32)
    localtime_s(&parts, &now);
#else
    localtime_r(&now, &parts);
#endif
    char text[16];
    return std::strftime(text, sizeof text, "%Y-%m-%d", &parts) ? text : "";
}

}  // namespace base
