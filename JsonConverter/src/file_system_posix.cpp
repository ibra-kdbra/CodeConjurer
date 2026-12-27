#include "file_system.hpp"

#include <algorithm>
#include <cerrno>
#include <new>
#include <string>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace jsonconverter::file_system {

namespace {

namespace fs = std::filesystem;

[[noreturn]] void fail(int reason) { throw std::system_error(reason, std::generic_category()); }

int open_file(const fs::path& file, int flags, mode_t mode = 0) {
    int descriptor = -1;
    do {
        descriptor = ::open(file.c_str(), flags | O_CLOEXEC, mode);
    } while (descriptor < 0 && errno == EINTR);
    return descriptor;
}

class Descriptor {
public:
    explicit Descriptor(int number) : number_(number) {
        if (number_ < 0) {
            fail(errno);
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    ~Descriptor() {
        if (number_ >= 0) {
            ::close(number_);
        }
    }

    int number() const noexcept { return number_; }

    // Some file systems report a failed write only here.
    void close() {
        // After EINTR Linux has closed the descriptor, so there is no second attempt.
        if (::close(std::exchange(number_, -1)) != 0 && errno != EINTR) {
            fail(errno);
        }
    }

private:
    int number_;
};

void write_all(int descriptor, std::string_view text) {
    constexpr std::size_t largest_step = std::size_t{1} << 30U;  // Linux writes less than 2 GiB at once
    while (!text.empty()) {
        const ssize_t written = ::write(descriptor, text.data(), std::min(text.size(), largest_step));
        if (written >= 0) {
            text.remove_prefix(static_cast<std::size_t>(written));
        } else if (errno != EINTR) {
            fail(errno);
        }
    }
}

void flush_to_disk(int descriptor) {
    // Some file systems do not know this operation and answer EINVAL or ENOTSUP.
    if (::fsync(descriptor) != 0 && errno != EINVAL && errno != ENOTSUP) {
        fail(errno);
    }
}

// The number in names such as /proc/self/fd/1 and /dev/fd/1, which stand for a file that this
// program has open. -1 for all other names.
int number_of_open_file(const fs::path& file) {
    const std::string name = file.filename().string();
    if (name.empty() || name.size() > 9 || name.find_first_not_of("0123456789") != std::string::npos) {
        return -1;
    }
    std::error_code error;
    const fs::path directory = fs::canonical(file.has_parent_path() ? file.parent_path() : fs::path("."), error);
    if (error) {
        return -1;
    }
    const bool lists_open_files = directory == "/dev/fd" || directory == fs::canonical("/proc/self/fd", error);
    return lists_open_files ? std::stoi(name) : -1;
}

// The file that a symbolic link finally leads to. It does not have to exist. The way ends at the
// name of an open file, although Linux shows it as a link: /dev/stdout is the file that was opened
// by whoever started the program, together with its place, and not the file that has its name.
fs::path behind_links(fs::path file) {
    constexpr int most_links = 40;  // as many as Linux follows
    for (int links = 0; number_of_open_file(file) < 0 && fs::is_symlink(fs::symlink_status(file)); ++links) {
        if (links == most_links) {
            fail(ELOOP);
        }
        file = file.parent_path() / fs::read_symlink(file);
    }
    return file;
}

// A new file in a directory, which disappears again unless it takes the place of the target.
class NewFile {
public:
    NewFile() = default;
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;
    ~NewFile() {
        if (!path_.empty()) {
            ::unlink(path_.c_str());
        }
    }

    /// `fill` gets the descriptor of the empty file and writes it.
    template <class Fill>
    void make(const fs::path& directory, mode_t mode, Fill fill) {
        if (make_without_a_name(directory, mode, fill)) {
            return;
        }
        int number = -1;
        take_name(directory, [&number, mode](const fs::path& name) {
            // O_EXCL: never a file, or a link, that someone else has put there.
            number = open_file(name, O_WRONLY | O_CREAT | O_EXCL, mode);
            return number >= 0;
        });
        Descriptor output(number);
        fill(output.number());
        output.close();
    }

    void replace(const fs::path& target) {
        if (::rename(path_.c_str(), target.c_str()) != 0) {
            fail(errno);
        }
        path_.clear();
    }

private:
    // Linux can give the file its name when it is finished. Then nothing is left behind if the
    // program is killed while it writes. False if the system or the file system cannot do that.
    template <class Fill>
    bool make_without_a_name([[maybe_unused]] const fs::path& directory, [[maybe_unused]] mode_t mode,
                             [[maybe_unused]] Fill& fill) {
#ifdef O_TMPFILE
        const int number = open_file(directory, O_WRONLY | O_TMPFILE, mode);
        if (number < 0) {
            return false;
        }
        Descriptor output(number);
        const std::string itself = "/proc/self/fd/" + std::to_string(number);
        if (::access(itself.c_str(), F_OK) != 0) {
            return false;
        }
        fill(number);
        try {
            take_name(directory, [&itself](const fs::path& name) {
                return ::linkat(AT_FDCWD, itself.c_str(), AT_FDCWD, name.c_str(), AT_SYMLINK_FOLLOW) == 0;
            });
        } catch (const std::system_error&) {
            return false;
        }
        output.close();
        return true;
#else
        return false;
#endif
    }

    // Calls `take` with one name after the other until it returns true. False with EEXIST means
    // that the name is in use.
    template <class Take>
    void take_name(const fs::path& directory, Take take) {
        constexpr int attempts = 10000;
        const std::string stem = ".jsonconverter-" + std::to_string(::getpid()) + "-";
        for (int number = 0; number < attempts; ++number) {
            fs::path name = directory / (stem + std::to_string(number));
            if (take(name)) {
                path_ = std::move(name);
                return;
            }
            if (errno != EEXIST) {
                fail(errno);
            }
        }
        fail(EEXIST);
    }

    fs::path path_;
};

void take_over_owner_and_mode(int descriptor, const struct stat& old) {
    struct stat now {};
    if (::fstat(descriptor, &now) != 0) {
        fail(errno);
    }
    mode_t mode = old.st_mode & 07777U;
    if (now.st_uid != old.st_uid || now.st_gid != old.st_gid) {
        if (::fchown(descriptor, old.st_uid, old.st_gid) != 0) {
            // Only the administrator may give files away. The group can often be kept.
            [[maybe_unused]] const int group = ::fchown(descriptor, static_cast<uid_t>(-1), old.st_gid);
            mode &= 0777U;  // "run as the owner" must not refer to a different owner
        }
    }
    if (::fchmod(descriptor, mode) != 0) {
        fail(errno);
    }
}

}  // namespace

std::string load(const fs::path& file, std::size_t max_bytes) {
    const Descriptor input(open_file(file, O_RDONLY));
    std::string text;
    struct stat status {};
    if (::fstat(input.number(), &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0) {
        const std::size_t expected = std::min(static_cast<std::size_t>(status.st_size), max_bytes);
        if (expected > text.max_size()) {
            throw std::bad_alloc();  // a file with holes in it can claim any size
        }
        text.reserve(expected);
    }
    char buffer[65536];
    while (text.size() <= max_bytes) {
        const ssize_t count = ::read(input.number(), buffer, sizeof buffer);
        if (count > 0) {
            text.append(buffer, static_cast<std::size_t>(count));
        } else if (count == 0) {
            break;
        } else if (errno != EINTR) {
            fail(errno);
        }
    }
    return text;
}

void save(const fs::path& file, std::string_view text) {
    const fs::path target = behind_links(file);
    if (const int number = number_of_open_file(target); number >= 0) {
        // The same open file: a second open() would start at its beginning.
        Descriptor output(::fcntl(number, F_DUPFD_CLOEXEC, 0));
        write_all(output.number(), text);
        output.close();
        return;
    }

    struct stat old {};
    const bool exists = ::stat(file.c_str(), &old) == 0;
    if (!exists && errno != ENOENT) {
        fail(errno);
    }
    if (exists && !S_ISREG(old.st_mode)) {
        // A pipe or a device cannot be replaced.
        Descriptor output(open_file(file, O_WRONLY));
        write_all(output.number(), text);
        output.close();
        return;
    }

    if (exists && ::faccessat(AT_FDCWD, target.c_str(), W_OK, AT_EACCESS) != 0) {
        fail(errno);  // renaming would get around the write protection of the file
    }
    const fs::path directory = target.has_parent_path() ? target.parent_path() : fs::path(".");
    NewFile replacement;
    // Until the new file has the permissions of the old one, nobody else may look into it.
    replacement.make(directory, exists ? 0600 : 0666, [&](int output) {
        write_all(output, text);
        if (exists) {
            take_over_owner_and_mode(output, old);
        }
        flush_to_disk(output);
    });
    replacement.replace(target);

    // The new name is also only safe on the disk once the directory is. The file itself is
    // complete by now, so a failure here is not worth an error.
    if (const int parent = open_file(directory, O_RDONLY | O_DIRECTORY); parent >= 0) {
        ::fsync(parent);
        ::close(parent);
    }
}

}  // namespace jsonconverter::file_system
