#pragma once

#include <filesystem>
#include <optional>
#include <string>

/// Small text files that must survive a crash, a full disk and several programs at the same time.
namespace snake {

/// Reads a file of at most one megabyte. Without a file the result is empty and so is `problem`; after an error the
/// result is empty and `problem` says why.
std::optional<std::string> read_file(const std::filesystem::path& path, std::string& problem);

/// Writes a new file into the same directory and renames it, so that there is always a complete one. Missing
/// directories are created.
bool replace_file(const std::filesystem::path& path, const std::string& text, std::string& problem);

/// Renames a file that cannot be used to NAME.damaged, or NAME.damaged-2 and so on, and returns the new name.
std::optional<std::filesystem::path> set_aside(const std::filesystem::path& path, std::string& problem);

/// Keeps other programs away from PATH while it exists, with a second file called PATH.lock.
class FileLock {
public:
    /// Waits up to five seconds.
    static std::optional<FileLock> take(const std::filesystem::path& path, std::string& problem);

    FileLock(FileLock&& other) noexcept;
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    FileLock& operator=(FileLock&&) = delete;
    ~FileLock();

private:
#ifdef _WIN32
    using Handle = void*;
#else
    using Handle = int;
#endif
    explicit FileLock(Handle handle) : handle_(handle) {}
    Handle handle_;
};

/// The usual directory for data of this program, if there is one: $XDG_DATA_HOME/snake, ~/.local/share/snake, or
/// %LOCALAPPDATA%\snake.
std::optional<std::filesystem::path> data_directory();

} // namespace snake
