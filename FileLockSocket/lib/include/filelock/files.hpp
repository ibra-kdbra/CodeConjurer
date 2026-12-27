// Input files that are allowed to be pipes, and output files that appear complete or not at all.
#pragma once

#include "filelock/stream.hpp"

#include <sys/types.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace filelock {

class UniqueFd {
public:
    UniqueFd() = default;
    explicit UniqueFd(int fd) : fd_(fd) {}
    ~UniqueFd() { reset(); }
    UniqueFd(UniqueFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd& operator=(UniqueFd&& other) noexcept
    {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    int get() const { return fd_; }
    explicit operator bool() const { return fd_ >= 0; }
    int release() { return std::exchange(fd_, -1); }
    void reset();

private:
    int fd_ = -1;
};

struct FileIdentity {
    dev_t device;
    ino_t inode;
    friend bool operator==(const FileIdentity& a, const FileIdentity& b)
    {
        return a.device == b.device && a.inode == b.inode;
    }
};

/// Reads a regular file, pipe, terminal or device from start to end. Notices when a regular file is changed
/// while it is being read, and reports that before the last bytes are handed out as the end.
class InputFile : public ByteSource {
public:
    /// Opening never blocks: with a named pipe, waiting for the writer is part of reading.
    static InputFile open(const std::string& path, Interrupt interrupt = {});
    static InputFile standardInput(Interrupt interrupt = {});

    std::size_t read(MutableBytes into) override;

    bool isRegular() const { return regular_; }
    /// How much a regular file delivers from the position at which it was handed over; standard input may have been
    /// read in part already. Empty for everything else, and for files that claim to be empty: those in /proc do so
    /// although they have content.
    std::optional<std::uint64_t> size() const;
    FileIdentity identity() const { return identity_; }
    const std::string& name() const { return name_; } // as it should appear in messages

private:
    InputFile(UniqueFd owned, int fd, std::string name, Interrupt interrupt);
    void requireUnchanged() const;

    UniqueFd owned_;
    int fd_;
    std::string name_;
    Interrupt interrupt_;
    bool regular_ = false;
    std::uint64_t size_ = 0;  // of the whole file
    std::uint64_t start_ = 0; // where reading began
    timespec modified_{};
    FileIdentity identity_{};
};

/// A new file under a random temporary name, mode 0600. Unless commit() succeeds, it disappears again.
class PendingFile : public ByteSink {
public:
    PendingFile(PendingFile&& other) noexcept;
    PendingFile& operator=(PendingFile&&) = delete;
    ~PendingFile() override;

    void write(ByteView data) override;

    /// Flush the content to the disk again and again while writing, so that the final flush has little left to
    /// do. A sender on the other end of a connection waits for that flush.
    void syncWhileWriting(bool enabled) { syncWhileWriting_ = enabled; }

    /// Syncs the content, gives the file its final name in one step, syncs the directory. Without `replace` that
    /// step fails if the name has come into existence in the meantime.
    void commit(const std::string& name, bool replace);

private:
    friend class OutputDirectory;
    PendingFile(UniqueFd directory, UniqueFd file, std::string temporaryName, Interrupt interrupt);

    UniqueFd directory_;
    UniqueFd file_;
    std::string temporaryName_; // empty once there is nothing to remove
    Interrupt interrupt_;
    bool syncWhileWriting_ = false;
    std::uint64_t unsynced_ = 0;
};

/// The directory that receives the output. It is opened once and everything is done relative to it, so it cannot
/// be exchanged for another one while the program works. All names are single components.
class OutputDirectory {
public:
    static OutputDirectory open(const std::string& path, Interrupt interrupt = {});

    void requireWritable() const;
    /// Throws Reason::Exists if there is any entry with this name, a dangling link included. With `replace`, files
    /// and links are not in the way, but everything else is: nobody wants a regular file in place of /dev/null.
    void requireFree(const std::string& name, bool replace) const;
    /// True if `name` is, or leads to, the given file.
    bool leadsTo(const std::string& name, const FileIdentity& file) const;
    /// Throws if the file system has less than `bytes` available.
    void requireSpace(std::uint64_t bytes) const;
    PendingFile createPending() const;

private:
    OutputDirectory(UniqueFd fd, std::string path, Interrupt interrupt)
        : fd_(std::move(fd)), path_(std::move(path)), interrupt_(interrupt) {}

    UniqueFd fd_;
    std::string path_;
    Interrupt interrupt_;
};

} // namespace filelock
