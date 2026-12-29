#include "tools/files.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <istream>
#include <iterator>
#include <map>
#include <memory>
#include <ostream>
#include <set>
#include <system_error>
#include <utility>

#include "model/text.hpp"
#include "tools/command_line.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fm {
namespace {

namespace fs = std::filesystem;

fs::path pathOf(const std::string& name) {
#ifdef _WIN32
    return fs::u8path(name);
#else
    return fs::path(name); // bytes, whatever they mean
#endif
}

// The opposite. With C++20, u8string() has a type of its own.
std::string textOf(const fs::path& path) {
#ifdef _WIN32
    const auto text = path.u8string();
    return {text.begin(), text.end()};
#else
    return path.string();
#endif
}

std::string shown(const std::string& name) { return name == "-" ? "standard input" : withoutCharacters(name, ""); }

[[noreturn]] void fail(const std::string& name, const std::string& reason) { throw FileError(shown(name) + ": " + reason); }

std::string reasonOf(int error) {
    switch (error) {
    case ENOENT: return "the file or its directory does not exist";
    case EACCES:
    case EPERM: return "no permission";
    case EISDIR: return "this is a directory";
    case ENOTDIR: return "a part of the path is no directory";
    case ENOSPC: return "no space is left on the device";
    case EFBIG: return "the file becomes larger than permitted";
    case EROFS: return "the file system is read-only";
    case ENAMETOOLONG: return "the name is too long";
    case EMFILE: return "too many files are open";
    default: return std::strerror(error);
    }
}

std::string reasonOf(const std::error_code& error) {
    // Only on POSIX systems the numbers are those of errno.
#ifdef _WIN32
    return error.message();
#else
    return reasonOf(error.value());
#endif
}

struct Closer {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using Handle = std::unique_ptr<std::FILE, Closer>;

Handle openFile(const fs::path& path, const char* mode) {
    errno = 0;
#ifdef _WIN32
    const std::wstring wide(mode, mode + std::strlen(mode));
    return Handle(_wfopen(path.c_str(), wide.c_str()));
#else
    return Handle(std::fopen(path.c_str(), mode));
#endif
}

// Only if there is no file of this name.
Handle createFile(const fs::path& path) {
    errno = 0;
#ifdef _WIN32
    const int number = _wopen(path.c_str(), _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    return Handle(number < 0 ? nullptr : _fdopen(number, "wb"));
#else
    const int number = ::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    return Handle(number < 0 ? nullptr : ::fdopen(number, "wb"));
#endif
}

// 0, or the number of the error.
int writeAll(Handle file, const std::string& contents) {
    errno = 0;
    const bool written = std::fwrite(contents.data(), 1, contents.size(), file.get()) == contents.size();
    const int writeError = errno;
    errno = 0;
    const bool closed = std::fclose(file.release()) == 0;
    if (!written) return writeError != 0 ? writeError : EIO;
    if (!closed) return errno != 0 ? errno : EIO;
    return 0;
}

bool isStandardOutput(const std::string& name) { return name == "-" || name == "/dev/stdout"; }

// Names for files that are open already. Whatever is behind them, it is written and not replaced.
bool isDescriptor(const std::string& name) {
    const auto beginsWith = [&](const std::string& start) { return name.compare(0, start.size(), start) == 0; };
    return beginsWith("/dev/fd/") || beginsWith("/dev/std") || (beginsWith("/proc/") && pathOf(name).parent_path().filename() == "fd");
}

// Devices, pipes and the like, which cannot be replaced by another file.
bool isSpecial(const std::string& name) {
    if (isDescriptor(name)) return true;
    std::error_code error;
    const fs::file_status status = fs::status(pathOf(name), error);
    return fs::exists(status) && !fs::is_regular_file(status) && !fs::is_directory(status);
}

// Follows links, so that the file is replaced and not the link to it.
fs::path targetOf(const std::string& name) {
    fs::path path = pathOf(name);
    std::error_code error;
    for (int i = 0; i < 40 && fs::is_symlink(fs::symlink_status(path, error)); ++i) {
        const fs::path next = fs::read_symlink(path, error);
        if (error) break;
        path = next.is_absolute() ? next : path.parent_path() / next;
    }
    return path;
}

bool sameFile(const std::string& input, const std::string& output) {
    std::error_code error;
    if (input != "-") return fs::equivalent(pathOf(input), pathOf(output), error) && !error;
#ifdef _WIN32
    return false;
#else
    struct stat first, second;
    return ::fstat(STDIN_FILENO, &first) == 0 && S_ISREG(first.st_mode) && ::stat(output.c_str(), &second) == 0 &&
           first.st_dev == second.st_dev && first.st_ino == second.st_ino;
#endif
}

bool mayWrite(const fs::path& path) {
#ifdef _WIN32
    return _waccess(path.c_str(), 2) == 0;
#else
    return ::access(path.c_str(), W_OK) == 0;
#endif
}

long processNumber() {
#ifdef _WIN32
    return _getpid();
#else
    return static_cast<long>(::getpid());
#endif
}

// A file that exists only while the outputs are written.
struct TemporaryFile {
    std::string name;
    TemporaryFile* previous = nullptr;
};

#ifndef _WIN32
// The newest one, for stopNow(). It changes only while the signals are blocked.
TemporaryFile* volatile newestTemporary = nullptr;
const int kStopSignals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGQUIT};

// Only functions that are permitted in the handler of a signal.
extern "C" void stopNow(int signal) {
    for (const TemporaryFile* file = newestTemporary; file != nullptr; file = file->previous) ::unlink(file->name.c_str());
    ::signal(signal, SIG_DFL);
    ::raise(signal);
}

class BlockedSignals {
public:
    BlockedSignals() {
        sigset_t signals;
        ::sigemptyset(&signals);
        for (const int signal : kStopSignals) ::sigaddset(&signals, signal);
        ::sigprocmask(SIG_BLOCK, &signals, &before_);
    }
    ~BlockedSignals() { ::sigprocmask(SIG_SETMASK, &before_, nullptr); }
    BlockedSignals(const BlockedSignals&) = delete;
    BlockedSignals& operator=(const BlockedSignals&) = delete;

private:
    sigset_t before_;
};
#endif

// The files that wait for their names. Whatever happens, no temporary file is left.
class PendingFiles {
public:
    struct File {
        TemporaryFile temporary;
        fs::path target;
        std::string shownName;
    };

    PendingFiles() = default;
    PendingFiles(const PendingFiles&) = delete;
    PendingFiles& operator=(const PendingFiles&) = delete;
    ~PendingFiles() {
        std::error_code error;
        for (std::size_t i = renamed_; i < files_.size(); ++i) fs::remove(pathOf(files_[i].temporary.name), error);
#ifndef _WIN32
        const BlockedSignals blocked;
        newestTemporary = nullptr;
#endif
    }

    // Creates a temporary file next to `target`; the handle is empty if that is not possible.
    Handle add(const fs::path& target, const std::string& shownName) {
#ifndef _WIN32
        const BlockedSignals blocked;
#endif
        Handle handle;
        std::string name;
        do name = textOf(target.parent_path() / (".fm" + std::to_string(processNumber()) + "-" + std::to_string(number_++) + ".tmp"));
        while (!(handle = createFile(pathOf(name))) && errno == EEXIST);
        if (!handle) return handle;
        files_.push_back({{name, files_.empty() ? nullptr : &files_.back().temporary}, target, shownName});
#ifndef _WIN32
        newestTemporary = &files_.back().temporary;
#endif
        return handle;
    }

    void renameAll() {
        for (; renamed_ < files_.size(); ++renamed_) {
            const File& file = files_[renamed_];
            std::error_code error;
            fs::rename(pathOf(file.temporary.name), file.target, error);
            if (error) fail(file.shownName, "cannot be replaced: " + reasonOf(error));
        }
    }
    const File& newest() const { return files_.back(); }

private:
    std::deque<File> files_; // stays where it is when another one is added
    std::size_t renamed_ = 0;
    unsigned long number_ = 0;
};

} // namespace

std::string readInput(const std::string& name, Streams& streams) {
    if (name.empty()) throw UsageError("the name of the input is empty");
    const std::string tooLarge = "the file is larger than 64 MiB";
    std::string data;
    if (name == "-") {
        char part[65536];
        while (streams.in.read(part, sizeof part), streams.in.gcount() > 0) {
            data.append(part, static_cast<std::size_t>(streams.in.gcount()));
            if (data.size() > kLargestInput) fail(name, tooLarge);
        }
        if (streams.in.bad()) fail(name, "error while reading");
    } else {
        if (isDirectory(name)) fail(name, "this is a directory");
        const Handle file = openFile(pathOf(name), "rb");
        if (!file) fail(name, errno == ENOENT ? "there is no such file" : "cannot be opened: " + reasonOf(errno));
        char part[65536];
        std::size_t count = 0;
        errno = 0;
        while ((count = std::fread(part, 1, sizeof part, file.get())) > 0) {
            data.append(part, count);
            if (data.size() > kLargestInput) fail(name, tooLarge);
        }
        if (std::ferror(file.get()) != 0)
            fail(name, "error while reading at byte " + std::to_string(data.size()) + (errno != 0 ? ": " + reasonOf(errno) : ""));
    }
    if (data.empty()) fail(name, "the file is empty");
    return data;
}

std::string fileNameOf(const std::string& name) { return name == "-" ? "stdin" : textOf(pathOf(name).filename()); }

std::string titleOf(const std::string& name) {
    return name == "-" ? "standard input" : withoutCharacters(asValidUtf8(fileNameOf(name)), "");
}

std::string joinPath(const std::string& directory, const std::string& file) {
    return directory.empty() ? file : textOf(pathOf(directory) / pathOf(file));
}

std::string directoryOf(const std::string& name) { return textOf(pathOf(name).parent_path()); }

bool isDirectory(const std::string& name) {
    std::error_code error;
    return fs::is_directory(pathOf(name), error);
}

void Outputs::add(const std::string& name, std::string contents) { files_.push_back({name, std::move(contents)}); }

void Outputs::check(const std::string& input, bool keepExisting) const {
    std::set<std::string> places;
    std::map<fs::path, fs::path> directories; // with the way to each one without links
    for (const File& file : files_) {
        if (file.name.empty()) throw UsageError("the name of an output file is empty");
        if (isStandardOutput(file.name)) {
            if (!places.insert("-").second) throw UsageError("two outputs go to the standard output");
            continue;
        }
        std::error_code error;
        const fs::file_status status = fs::status(pathOf(file.name), error);
        if (status.type() == fs::file_type::none) fail(file.name, "cannot be written: " + reasonOf(error));
        if (fs::is_directory(status)) fail(file.name, "this is a directory");
        if (fs::exists(status) && sameFile(input, file.name)) fail(file.name, "this is the input file");
        if (isSpecial(file.name)) continue;

        const fs::path target = targetOf(file.name);
        const auto found = directories.emplace(target.parent_path(), fs::path());
        if (found.second) {
            const fs::path directory = target.has_parent_path() ? target.parent_path() : fs::path(".");
            if (!fs::is_directory(directory, error)) fail(file.name, "the directory does not exist");
            found.first->second = fs::canonical(directory, error);
        }
        if (!places.insert(textOf(found.first->second / target.filename())).second)
            throw UsageError(shown(file.name) + ": two outputs have the same name");
        if (fs::exists(status) && keepExisting) fail(file.name, "the file exists already (--no-clobber)");
        if (fs::exists(status) && !mayWrite(target)) fail(file.name, "the file is write-protected");
    }
}

void Outputs::write(Streams& streams) const {
    PendingFiles pending;
    for (const File& file : files_) {
        if (isStandardOutput(file.name) || isSpecial(file.name)) continue;
        const fs::path target = targetOf(file.name);
        Handle handle = pending.add(target, file.name);
        if (!handle) fail(file.name, "cannot be written: " + reasonOf(errno));
        const int error = writeAll(std::move(handle), file.contents);
        if (error != 0) fail(file.name, "cannot be written: " + reasonOf(error));
        std::error_code ignored;
        const fs::file_status old = fs::status(target, ignored);
        if (fs::exists(old)) fs::permissions(pathOf(pending.newest().temporary.name), old.permissions(), ignored);
    }
    for (const File& file : files_) {
        if (isStandardOutput(file.name)) {
            errno = 0;
            streams.out.write(file.contents.data(), static_cast<std::streamsize>(file.contents.size()));
            streams.out.flush();
            if (!streams.out) throw FileError("standard output: cannot be written" + (errno != 0 ? ": " + reasonOf(errno) : std::string()));
        } else if (isSpecial(file.name)) {
            Handle handle = openFile(pathOf(file.name), "ab");
            if (!handle) fail(file.name, "cannot be opened: " + reasonOf(errno));
            const int error = writeAll(std::move(handle), file.contents);
            if (error != 0) fail(file.name, "cannot be written: " + reasonOf(error));
        }
    }
    pending.renameAll();
}

void removeTemporaryFilesWhenStopped() {
#ifndef _WIN32
    for (const int signal : kStopSignals) {
        struct sigaction action = {};
        // Whoever started the program may want it to go on, like nohup.
        if (::sigaction(signal, nullptr, &action) != 0 || action.sa_handler == SIG_IGN) continue;
        action = {};
        action.sa_handler = stopNow;
        ::sigemptyset(&action.sa_mask);
        ::sigaction(signal, &action, nullptr);
    }
#endif
}

} // namespace fm
