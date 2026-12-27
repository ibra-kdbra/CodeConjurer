#include "safe_file.h"

#include "environment.h"
#include "random.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace snake {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t largest_file = 1024 * 1024;
constexpr int lock_attempts = 250; // 20 ms each

std::string shown(const fs::path& path)
{
    return path.u8string();
}

#ifdef _WIN32

using Descriptor = HANDLE;
const Descriptor no_descriptor = INVALID_HANDLE_VALUE;

std::string last_error()
{
    return std::system_category().message(static_cast<int>(GetLastError()));
}

void close_descriptor(Descriptor descriptor) { CloseHandle(descriptor); }

Descriptor open_to_read(const fs::path& path, bool& missing)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD error = GetLastError();
    missing = file == INVALID_HANDLE_VALUE && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
    return file;
}

bool is_regular(Descriptor descriptor)
{
    BY_HANDLE_FILE_INFORMATION information;
    return GetFileInformationByHandle(descriptor, &information)
           && !(information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

long read_some(Descriptor descriptor, char* bytes, std::size_t size)
{
    DWORD count = 0;
    return ReadFile(descriptor, bytes, static_cast<DWORD>(size), &count, nullptr) ? static_cast<long>(count) : -1;
}

Descriptor create_new(const fs::path& path, const fs::path&)
{
    return CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool already_there() { return GetLastError() == ERROR_FILE_EXISTS; }

bool write_and_close(Descriptor descriptor, const std::string& text)
{
    DWORD count = 0;
    bool good = WriteFile(descriptor, text.data(), static_cast<DWORD>(text.size()), &count, nullptr)
                && count == text.size() && FlushFileBuffers(descriptor);
    const DWORD error = GetLastError();
    good = CloseHandle(descriptor) && good;
    SetLastError(error);
    return good;
}

bool rename_over(const fs::path& from, const fs::path& to)
{
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

/// Windows only lets administrators and developers make links, so there they are no trap.
bool everybody_can_write(const fs::path&) { return false; }

Descriptor open_lock(const fs::path& path, bool& busy)
{
    // Nobody else can open the file while this handle is open.
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                    FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    busy = file == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    return file;
}

#else

using Descriptor = int;
constexpr Descriptor no_descriptor = -1;

std::string last_error()
{
    return std::generic_category().message(errno);
}

void close_descriptor(Descriptor descriptor) { ::close(descriptor); }

Descriptor open_to_read(const fs::path& path, bool& missing)
{
    // O_NONBLOCK: a pipe in this place must not stop the program.
    const int file = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    missing = file < 0 && (errno == ENOENT || errno == ENOTDIR);
    return file;
}

bool is_regular(Descriptor descriptor)
{
    struct stat status;
    return ::fstat(descriptor, &status) == 0 && S_ISREG(status.st_mode);
}

long read_some(Descriptor descriptor, char* bytes, std::size_t size)
{
    ssize_t count;
    do {
        count = ::read(descriptor, bytes, size);
    } while (count < 0 && errno == EINTR);
    return static_cast<long>(count);
}

Descriptor create_new(const fs::path& path, const fs::path& model)
{
    const int file = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
    struct stat status;
    if (file >= 0 && ::lstat(model.c_str(), &status) == 0 && S_ISREG(status.st_mode)
        && ::fchmod(file, status.st_mode & 0777) != 0) {
        // The file keeps the rights of a new one.
    }
    return file;
}

bool already_there() { return errno == EEXIST; }

bool write_and_close(Descriptor descriptor, const std::string& text)
{
    std::size_t done = 0;
    bool good = true;
    while (good && done < text.size()) {
        const ssize_t count = ::write(descriptor, text.data() + done, text.size() - done);
        if (count >= 0)
            done += static_cast<std::size_t>(count);
        else
            good = errno == EINTR;
    }
    good = good && ::fsync(descriptor) == 0;
    const int error = errno;
    if (::close(descriptor) != 0 && good)
        return false;
    errno = error;
    return good;
}

bool rename_over(const fs::path& from, const fs::path& to) { return ::rename(from.c_str(), to.c_str()) == 0; }

bool everybody_can_write(const fs::path& directory)
{
    struct stat status;
    return ::stat(directory.c_str(), &status) != 0 || (status.st_mode & S_IWOTH) != 0;
}

Descriptor open_lock(const fs::path& path, bool& busy)
{
    busy = false;
    const int file = ::open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0666);
    if (file < 0)
        return no_descriptor;
    struct flock whole;
    std::memset(&whole, 0, sizeof whole);
    whole.l_type = F_WRLCK;
    whole.l_whence = SEEK_SET;
    if (!is_regular(file)) {
        ::close(file);
        errno = EINVAL;
        return no_descriptor;
    }
    if (::fcntl(file, F_SETLK, &whole) != 0) {
        busy = errno == EACCES || errno == EAGAIN;
        const int error = errno;
        ::close(file);
        errno = error;
        return no_descriptor;
    }
    return file;
}

#endif

/// A link in a directory that everybody can write to may be a trap. This finds one that leads to the file, or to a
/// directory on the way to it.
std::optional<fs::path> trap_on_the_way(const fs::path& path)
{
    fs::path part;
    for (const fs::path& name : path) {
        const fs::path directory = part.empty() ? fs::path(".") : part;
        part /= name;
        std::error_code error;
        if (fs::symlink_status(part, error).type() == fs::file_type::symlink && everybody_can_write(directory))
            return part;
    }
    return std::nullopt;
}

/// The file that is really meant. Links in private directories may lead somewhere else.
std::optional<fs::path> follow(const fs::path& path, std::string& problem)
{
    if (const std::optional<fs::path> trap = trap_on_the_way(path)) {
        problem = shown(*trap) + " is a link in a directory that everybody can write to; it is not followed";
        return std::nullopt;
    }
    std::error_code error;
    if (fs::symlink_status(path, error).type() != fs::file_type::symlink)
        return path;
    const fs::path target = fs::canonical(path, error);
    if (error) {
        problem = shown(path) + " is a link that leads nowhere";
        return std::nullopt;
    }
    return target;
}

bool make_parent(const fs::path& path, std::string& problem)
{
    std::error_code error;
    if (path.has_parent_path() && !fs::is_directory(path.parent_path(), error)) {
        fs::create_directories(path.parent_path(), error);
        if (error) {
            problem = "cannot create " + shown(path.parent_path()) + ": " + error.message();
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<std::string> read_file(const fs::path& path, std::string& problem)
{
    problem.clear();
    const std::optional<fs::path> real = follow(path, problem);
    if (!real)
        return std::nullopt;
    bool missing = false;
    const Descriptor file = open_to_read(*real, missing);
    if (file == no_descriptor) {
        if (!missing)
            problem = "cannot read " + shown(path) + ": " + last_error();
        return std::nullopt;
    }
    std::string text;
    if (!is_regular(file)) {
        problem = shown(path) + " is not a regular file";
    } else {
        char bytes[16384];
        long count = 0;
        while (text.size() <= largest_file && (count = read_some(file, bytes, sizeof bytes)) > 0)
            text.append(bytes, static_cast<std::size_t>(count));
        if (count < 0)
            problem = "cannot read " + shown(path) + ": " + last_error();
        else if (text.size() > largest_file)
            problem = shown(path) + " is too large";
    }
    close_descriptor(file);
    if (!problem.empty())
        return std::nullopt;
    return text;
}

bool replace_file(const fs::path& path, const std::string& text, std::string& problem)
{
    problem.clear();
    const std::optional<fs::path> real = follow(path, problem);
    if (!real || !make_parent(*real, problem))
        return false;
    std::error_code error;
    if (fs::exists(*real, error) && !fs::is_regular_file(*real, error)) {
        problem = shown(path) + " is not a regular file";
        return false;
    }

    // The name only has to be free; create_new() never opens a file that is there.
    const auto clock = std::chrono::steady_clock::now().time_since_epoch().count();
    Random names(static_cast<std::uint64_t>(clock));
    fs::path temporary;
    Descriptor file = no_descriptor;
    for (int attempt = 0; attempt < 100 && file == no_descriptor; ++attempt) {
        temporary = *real;
        temporary += "." + std::to_string(names.next()) + ".new";
        file = create_new(temporary, *real);
        if (file == no_descriptor && !already_there())
            break;
    }
    if (file == no_descriptor) {
        problem = "cannot write into the directory of " + shown(path) + ": " + last_error();
        return false;
    }
    if (!write_and_close(file, text) || !rename_over(temporary, *real)) {
        problem = "cannot write " + shown(path) + ": " + last_error();
        fs::remove(temporary, error);
        return false;
    }
    return true;
}

std::optional<fs::path> set_aside(const fs::path& path, std::string& problem)
{
    problem.clear();
    for (int number = 1; number <= 100; ++number) {
        fs::path target = path;
        target += number == 1 ? std::string(".damaged") : ".damaged-" + std::to_string(number);
        std::error_code error;
        if (fs::symlink_status(target, error).type() != fs::file_type::not_found)
            continue;
        fs::rename(path, target, error);
        if (!error)
            return target;
        problem = "cannot rename " + shown(path) + ": " + error.message();
        return std::nullopt;
    }
    problem = "cannot rename " + shown(path) + ": there are too many damaged files already";
    return std::nullopt;
}

std::optional<FileLock> FileLock::take(const fs::path& path, std::string& problem)
{
    problem.clear();
    const std::optional<fs::path> real = follow(path, problem);
    if (!real || !make_parent(*real, problem))
        return std::nullopt;
    fs::path name = *real;
    name += ".lock";
    for (int attempt = 0; attempt < lock_attempts; ++attempt) {
        bool busy = false;
        const Descriptor file = open_lock(name, busy);
        if (file != no_descriptor)
            return FileLock(file);
        if (!busy)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    problem = "cannot lock " + shown(name) + ": " + last_error();
    return std::nullopt;
}

FileLock::FileLock(FileLock&& other) noexcept : handle_(other.handle_)
{
    other.handle_ = no_descriptor;
}

FileLock::~FileLock()
{
    if (handle_ != no_descriptor)
        close_descriptor(handle_);
}

std::optional<fs::path> data_directory()
{
#ifdef _WIN32
    const std::optional<std::string> local = environment("LOCALAPPDATA");
    if (!local)
        return std::nullopt;
    return fs::path(*local) / "snake";
#else
    // A relative path in XDG_DATA_HOME is not valid and counts as missing.
    const std::optional<std::string> data = environment("XDG_DATA_HOME");
    if (data && data->front() == '/')
        return fs::path(*data) / "snake";
    std::optional<std::string> home = environment("HOME");
    if (!home) {
        const passwd* user = ::getpwuid(::getuid());
        if (user != nullptr && user->pw_dir != nullptr)
            home = user->pw_dir;
    }
    if (!home || home->empty() || home->front() != '/')
        return std::nullopt;
    return fs::path(*home) / ".local" / "share" / "snake";
#endif
}

} // namespace snake
