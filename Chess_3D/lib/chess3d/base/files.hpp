// Files that are either complete or not there, and the places where a program keeps its data.
#pragma once

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace base {

namespace fs = std::filesystem;

/// Writes a file under a temporary name beside the target. Only commit() gives it its name, so an old file stays until the new one is
/// complete. Devices and pipes are written directly. Without commit() nothing is left behind.
class OutputFile {
public:
    explicit OutputFile(const fs::path& target);
    ~OutputFile();
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;

    /// After a failure all further calls do nothing; commit() reports it.
    void write(std::string_view data);
    bool commit(std::string& error);

private:
    void fail(int code);

    fs::path target_;
    fs::path temporary_;  // empty if the target is written directly
    std::FILE* file_ = nullptr;
    std::string error_;
};

bool writeFile(const fs::path& target, std::string_view data, std::string& error);

/// The content of a regular file of limited size.
std::optional<std::string> readFile(const fs::path& path, std::size_t limit, std::string& error);

/// Gives a damaged file another name that does not exist yet, and returns it. Empty if that is not possible.
fs::path setAside(const fs::path& path);

/// A lock that another copy of the program respects. It ends with the program at the latest.
class FileLock {
public:
    FileLock() = default;
    FileLock(FileLock&& other) noexcept;
    FileLock& operator=(FileLock&& other) noexcept;
    ~FileLock();

    /// Takes the lock without waiting. False if somebody else has it or the file cannot be made.
    bool take(const fs::path& path);
    bool held() const;

private:
    void release();
#if defined(_WIN32)
    void* handle_ = nullptr;
#else
    int descriptor_ = -1;
#endif
};

/// $XDG_CONFIG_HOME/NAME, or .config/NAME in the home directory; %APPDATA%\NAME on Windows. Empty if there is no such place.
fs::path configDirectory(const std::string& name);
/// $XDG_STATE_HOME/NAME, or .local/state/NAME in the home directory; %APPDATA%\NAME on Windows.
fs::path stateDirectory(const std::string& name);

/// The day in local time, for example "2024-02-29".
std::string today();

}  // namespace base
