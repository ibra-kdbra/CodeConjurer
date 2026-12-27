#include "filelock/files.hpp"

#include "filelock/crypto.hpp"
#include "filelock/failure.hpp"
#include "filelock/names.hpp"
#include "publish.hpp"

#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>

namespace filelock {
namespace {

constexpr std::uint64_t kSyncInterval = std::uint64_t{64} << 20;

std::string quoted(const std::string& name) { return "\"" + printable(name) + "\""; }

[[noreturn]] void refuseExisting(const std::string& name)
{
    throw Failure(Reason::Exists, quoted(name) + " already exists");
}

FileIdentity identityOf(const struct stat& status) { return {status.st_dev, status.st_ino}; }

/// Directories on some file systems cannot be synced; that is no reason to call the result a failure.
void syncDirectory(int directory, const std::string& name)
{
    if (::fsync(directory) != 0 && errno != EINVAL && errno != ENOTSUP && errno != EBADF && errno != EROFS)
        throwSystem(quoted(name) + " is complete, but its directory could not be synced", errno);
}

} // namespace

bool Interrupt::raised() const
{
    if (fd_ < 0)
        return false;
    pollfd entry{fd_, POLLIN, 0};
    return ::poll(&entry, 1, 0) > 0;
}

void Interrupt::check() const
{
    if (raised())
        throw Failure(Reason::Interrupted, "interrupted");
}

void UniqueFd::reset()
{
    if (fd_ >= 0)
        ::close(fd_);
    fd_ = -1;
}

InputFile::InputFile(UniqueFd owned, int fd, std::string name, Interrupt interrupt)
    : owned_(std::move(owned)), fd_(fd), name_(std::move(name)), interrupt_(interrupt)
{
    struct stat status{};
    if (::fstat(fd_, &status) != 0)
        throwSystem("cannot examine " + name_, errno);
    if (S_ISDIR(status.st_mode))
        throw Failure(Reason::System, name_ + " is a directory");
    regular_ = S_ISREG(status.st_mode);
    const int flags = ::fcntl(fd_, F_GETFL);
    if (flags >= 0 && (flags & O_ACCMODE) == O_WRONLY)
        throw Failure(Reason::System, name_ + " is not open for reading");
    size_ = regular_ ? static_cast<std::uint64_t>(status.st_size) : 0;
    const off_t position = regular_ ? ::lseek(fd_, 0, SEEK_CUR) : 0;
    start_ = position > 0 ? static_cast<std::uint64_t>(position) : 0;
    modified_ = status.st_mtim;
    identity_ = identityOf(status);
}

InputFile InputFile::open(const std::string& path, Interrupt interrupt)
{
    UniqueFd fd(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
    if (!fd)
        throwSystem("cannot open " + quoted(path), errno);
    const int number = fd.get();
    return InputFile(std::move(fd), number, quoted(path), interrupt);
}

InputFile InputFile::standardInput(Interrupt interrupt)
{
    return InputFile(UniqueFd(), STDIN_FILENO, "standard input", interrupt);
}

std::optional<std::uint64_t> InputFile::size() const
{
    if (!regular_ || size_ <= start_)
        return std::nullopt;
    return size_ - start_;
}

void InputFile::requireUnchanged() const
{
    struct stat status{};
    if (::fstat(fd_, &status) != 0)
        throwSystem("cannot examine " + name_, errno);
    if (static_cast<std::uint64_t>(status.st_size) != size_ || status.st_mtim.tv_sec != modified_.tv_sec ||
        status.st_mtim.tv_nsec != modified_.tv_nsec)
        throw Failure(Reason::System, name_ + " was changed while it was being read");
}

std::size_t InputFile::read(MutableBytes into)
{
    std::size_t filled = 0;
    while (filled < into.size) {
        if (regular_) {
            interrupt_.check();
        } else {
            // Waiting happens here and not in read(), because here a stop request can end it. That also covers a
            // named pipe nobody has opened for writing yet.
            pollfd entries[2] = {{fd_, POLLIN, 0}, {interrupt_.fd(), POLLIN, 0}};
            if (::poll(entries, 2, -1) < 0) {
                if (errno == EINTR)
                    continue;
                throwSystem("cannot wait for " + name_, errno);
            }
            if (entries[1].revents != 0)
                interrupt_.check();
            if (entries[0].revents == 0)
                continue;
        }
        const ssize_t got = ::read(fd_, into.data + filled, into.size - filled);
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            throwSystem("cannot read " + name_, errno);
        }
        if (got == 0) {
            if (regular_)
                requireUnchanged();
            break;
        }
        filled += static_cast<std::size_t>(got);
    }
    return filled;
}

PendingFile::PendingFile(UniqueFd directory, UniqueFd file, std::string temporaryName, Interrupt interrupt)
    : directory_(std::move(directory)), file_(std::move(file)), temporaryName_(std::move(temporaryName)),
      interrupt_(interrupt)
{
}

PendingFile::PendingFile(PendingFile&& other) noexcept
    : directory_(std::move(other.directory_)), file_(std::move(other.file_)),
      temporaryName_(std::exchange(other.temporaryName_, {})), interrupt_(other.interrupt_),
      syncWhileWriting_(other.syncWhileWriting_), unsynced_(other.unsynced_)
{
}

PendingFile::~PendingFile()
{
    if (!temporaryName_.empty())
        ::unlinkat(directory_.get(), temporaryName_.c_str(), 0);
}

void PendingFile::write(ByteView data)
{
    interrupt_.check();
    for (std::size_t done = 0; done < data.size;) {
        const ssize_t written = ::write(file_.get(), data.data + done, data.size - done);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            throwSystem("cannot write the output", written < 0 ? errno : EIO);
        done += static_cast<std::size_t>(written);
    }
    unsynced_ += data.size;
    if (syncWhileWriting_ && unsynced_ >= kSyncInterval) {
        if (::fdatasync(file_.get()) != 0)
            throwSystem("cannot write the output to the disk", errno);
        unsynced_ = 0;
    }
}

void PendingFile::commit(const std::string& name, bool replace)
{
    if (::fsync(file_.get()) != 0)
        throwSystem("cannot write the output to the disk", errno);
    if (::close(file_.release()) != 0)
        throwSystem("cannot finish the output", errno);
    interrupt_.check();
    const int error = publish(directory_.get(), temporaryName_, name, replace, PublishStep::Rename);
    if (error == EEXIST)
        refuseExisting(name);
    if (error != 0)
        throwSystem("cannot give the output its name " + quoted(name), error);
    temporaryName_.clear();
    syncDirectory(directory_.get(), name);
}

int publish(int directory, const std::string& temporary, const std::string& name, bool replace, PublishStep first)
{
    if (replace)
        return ::renameat(directory, temporary.c_str(), directory, name.c_str()) == 0 ? 0 : errno;
    if (first == PublishStep::Rename) {
        if (::renameat2(directory, temporary.c_str(), directory, name.c_str(), RENAME_NOREPLACE) == 0)
            return 0;
        if (errno != EINVAL && errno != ENOSYS)
            return errno;
    }
    // Some file systems do not know a rename that refuses to replace. A hard link refuses just as reliably.
    if (::linkat(directory, temporary.c_str(), directory, name.c_str(), 0) != 0)
        return errno;
    ::unlinkat(directory, temporary.c_str(), 0);
    return 0;
}

OutputDirectory OutputDirectory::open(const std::string& path, Interrupt interrupt)
{
    UniqueFd fd(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!fd && errno == EACCES) // may be writable without being readable; then it cannot be synced
        fd = UniqueFd(::open(path.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (!fd)
        throwSystem("cannot open the directory " + quoted(path), errno);
    return OutputDirectory(std::move(fd), path, interrupt);
}

void OutputDirectory::requireWritable() const
{
    if (::faccessat(fd_.get(), ".", W_OK | X_OK, AT_EACCESS) != 0)
        throwSystem("cannot create files in the directory " + quoted(path_), errno);
}

void OutputDirectory::requireFree(const std::string& name, bool replace) const
{
    struct stat status{};
    if (::fstatat(fd_.get(), name.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT)
            return;
        throwSystem("cannot examine " + quoted(name), errno);
    }
    if (!replace)
        refuseExisting(name);
    if (!S_ISREG(status.st_mode) && !S_ISLNK(status.st_mode))
        throw Failure(Reason::Exists, quoted(name) + (S_ISDIR(status.st_mode) ? " is a directory" : " is not a file") +
                                          " and is not replaced");
}

bool OutputDirectory::leadsTo(const std::string& name, const FileIdentity& file) const
{
    for (const int flags : {AT_SYMLINK_NOFOLLOW, 0}) {
        struct stat status{};
        if (::fstatat(fd_.get(), name.c_str(), &status, flags) == 0 && identityOf(status) == file)
            return true;
    }
    return false;
}

void OutputDirectory::requireSpace(std::uint64_t bytes) const
{
    struct statvfs status{};
    // Some special file systems report no size at all. Writing will tell.
    if (::fstatvfs(fd_.get(), &status) != 0 || status.f_blocks == 0 || status.f_frsize == 0)
        return;
    if (bytes / status.f_frsize > status.f_bavail)
        throw Failure(Reason::System, "not enough free space for " + std::to_string(bytes) + " bytes");
}

PendingFile OutputDirectory::createPending() const
{
    UniqueFd directory(::fcntl(fd_.get(), F_DUPFD_CLOEXEC, 3));
    if (!directory)
        throwSystem("cannot use the output directory", errno);
    for (int attempt = 0;; ++attempt) {
        std::array<std::uint8_t, 8> random{};
        fillRandom(random);
        std::string name = ".filelock-" + toHex(random) + ".part";
        UniqueFd file(::openat(fd_.get(), name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (!file) {
            if (errno == EEXIST && attempt < 100)
                continue;
            throwSystem("cannot create a file in the directory " + quoted(path_), errno);
        }
        PendingFile pending(std::move(directory), std::move(file), std::move(name), interrupt_);
        // The umask can only have taken permissions away, but the result should not depend on it.
        if (::fchmod(pending.file_.get(), 0600) != 0)
            throwSystem("cannot set the permissions of the output", errno);
        return pending;
    }
}

} // namespace filelock
