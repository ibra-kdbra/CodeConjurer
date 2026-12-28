#include "files/os.hpp"

#include <dirent.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace files {

int Os::open_at(int directory, const std::string& name, int flags, mode_t mode) {
    int file;
    do {
        file = openat(directory, name.c_str(), flags | O_CLOEXEC, mode);
    } while (file < 0 && errno == EINTR);
    return file;
}

int Os::close_file(int file) { return close(file); }

ssize_t Os::read_some(int file, char* buffer, std::size_t size) {
    ssize_t count;
    do {
        count = read(file, buffer, size);
    } while (count < 0 && errno == EINTR);
    return count;
}

ssize_t Os::write_some(int file, const char* buffer, std::size_t size) {
    ssize_t count;
    do {
        count = write(file, buffer, size);
    } while (count < 0 && errno == EINTR);
    return count;
}

off_t Os::seek(int file, off_t offset, int whence) { return lseek(file, offset, whence); }
int Os::set_size(int file, off_t size) { return ftruncate(file, size); }
int Os::sync(int file) { return fsync(file); }

int Os::stat_at(int directory, const std::string& name, struct stat& result, bool follow) {
    return fstatat(directory, name.c_str(), &result, follow ? 0 : AT_SYMLINK_NOFOLLOW);
}

int Os::stat_file(int file, struct stat& result) { return fstat(file, &result); }

int Os::may_change(int directory) {
    // Without the flag the kernel decides itself, also about access control lists. With it an old kernel leaves this to
    // the library, which knows only the nine letters.
    const bool own_rights = geteuid() == getuid() && getegid() == getgid();
    return faccessat(directory, ".", W_OK | X_OK, own_rights ? 0 : AT_EACCESS);
}

bool Os::is_mount_point(int directory) {
#ifdef STATX_ATTR_MOUNT_ROOT
    struct statx info {};
    return statx(directory, "", AT_EMPTY_PATH | AT_NO_AUTOMOUNT, 0, &info) == 0 &&
           (info.stx_attributes & STATX_ATTR_MOUNT_ROOT) != 0;
#else
    (void)directory;
    return false;
#endif
}

int Os::list(int directory, std::vector<std::string>& names) {
    names.clear();
    // Opened anew, because reading moves a position that all copies of a handle share.
    constexpr int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
    int own = openat(directory, ".", flags);
    if (own < 0 && errno == EACCES) {
        // The name "." needs the permission to enter the directory, which is more than the permission to list it.
        own = open(("/proc/self/fd/" + std::to_string(directory)).c_str(), flags);
        if (own < 0) errno = EACCES;
    }
    if (own < 0) return -1;
    DIR* const stream = fdopendir(own);
    if (!stream) {
        const int error = errno;
        close(own);
        errno = error;
        return -1;
    }
    errno = 0;
    while (const dirent* entry = readdir(stream)) {
        if (std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0) names.emplace_back(entry->d_name);
        errno = 0;
    }
    const int error = errno;
    closedir(stream);
    errno = error;
    return error == 0 ? 0 : -1;
}

ssize_t Os::read_link(int directory, const std::string& name, char* buffer, std::size_t size) {
    return readlinkat(directory, name.c_str(), buffer, size);
}

int Os::rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name) {
#ifdef SYS_renameat2
    constexpr unsigned no_replace = 1;  // RENAME_NOREPLACE
    return static_cast<int>(syscall(SYS_renameat2, from, old_name.c_str(), to, new_name.c_str(), no_replace));
#else
    (void)from, (void)old_name, (void)to, (void)new_name;
    errno = ENOSYS;
    return -1;
#endif
}

int Os::rename_exclusive(int from, const std::string& old_name, int to, const std::string& new_name) {
    if (rename_if_free(from, old_name, to, new_name) == 0) return 0;
    if (errno != EINVAL && errno != ENOSYS && errno != ENOTSUP) return -1;

    struct stat entry {};
    if (stat_at(from, old_name, entry, false) != 0) return -1;
    const bool is_directory = S_ISDIR(entry.st_mode);
    // A second name is given only if it is free, and then the first one goes. Directories cannot have two names.
    if (!is_directory) {
        if (add_name(from, old_name, to, new_name) == 0) {
            if (remove(from, old_name, false) == 0 || errno == ENOENT) return 0;
            const int error = errno;
            remove(to, new_name, false);
            errno = error;
            return -1;
        }
        if (errno == EEXIST || errno == EXDEV) return -1;
    }

    // Not every file system knows second names either. The name is taken with something of our own first, which fails if it
    // exists. Then only this is replaced. An empty directory can be replaced by a directory, a file by everything else.
    if (is_directory) {
        if (make_directory(to, new_name, 0700) != 0) return -1;
    } else {
        const int place = open_at(to, new_name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (place < 0) return -1;
        close_file(place);
    }
    if (rename_over(from, old_name, to, new_name) == 0) return 0;
    const int error = errno;
    remove(to, new_name, is_directory);
    errno = error;
    return -1;
}

int Os::rename_over(int from, const std::string& old_name, int to, const std::string& new_name) {
    return renameat(from, old_name.c_str(), to, new_name.c_str());
}

int Os::remove(int directory, const std::string& name, bool is_directory) {
    return unlinkat(directory, name.c_str(), is_directory ? AT_REMOVEDIR : 0);
}

int Os::make_directory(int directory, const std::string& name, mode_t mode) {
    return mkdirat(directory, name.c_str(), mode);
}
int Os::make_pipe(int directory, const std::string& name, mode_t mode) { return mkfifoat(directory, name.c_str(), mode); }
int Os::make_link(const std::string& target, int directory, const std::string& name) {
    return symlinkat(target.c_str(), directory, name.c_str());
}
int Os::add_name(int from, const std::string& old_name, int to, const std::string& new_name) {
    return linkat(from, old_name.c_str(), to, new_name.c_str(), 0);
}

int Os::set_mode(int file, mode_t mode) { return fchmod(file, mode); }
int Os::set_mode_at(int directory, const std::string& name, mode_t mode) {
    return fchmodat(directory, name.c_str(), mode, 0);
}
int Os::set_owner(int file, uid_t user, gid_t group) { return fchown(file, user, group); }
int Os::set_owner_at(int directory, const std::string& name, uid_t user, gid_t group) {
    return fchownat(directory, name.c_str(), user, group, AT_SYMLINK_NOFOLLOW);
}
int Os::set_times(int file, const struct stat& like) {
    const timespec times[2] = {like.st_atim, like.st_mtim};
    return futimens(file, times);
}
int Os::set_times_at(int directory, const std::string& name, const struct stat& like) {
    const timespec times[2] = {like.st_atim, like.st_mtim};
    return utimensat(directory, name.c_str(), times, AT_SYMLINK_NOFOLLOW);
}

int Os::list_attributes(int file, std::vector<std::string>& names) {
    names.clear();
    std::string all;
    for (;;) {
        const ssize_t size = flistxattr(file, nullptr, 0);
        if (size < 0) return -1;
        all.resize(static_cast<std::size_t>(size));
        const ssize_t used = size == 0 ? 0 : flistxattr(file, all.data(), all.size());
        if (used < 0 && errno == ERANGE) continue;  // one was added in the meantime
        if (used < 0) return -1;
        all.resize(static_cast<std::size_t>(used));
        break;
    }
    for (std::size_t begin = 0; begin < all.size(); begin += names.back().size() + 1) names.emplace_back(all.c_str() + begin);
    return 0;
}

int Os::get_attribute(int file, const std::string& name, std::string& value) {
    for (;;) {
        const ssize_t size = fgetxattr(file, name.c_str(), nullptr, 0);
        if (size < 0) return -1;
        value.resize(static_cast<std::size_t>(size));
        const ssize_t used = size == 0 ? 0 : fgetxattr(file, name.c_str(), value.data(), value.size());
        if (used < 0 && errno == ERANGE) continue;
        if (used < 0) return -1;
        value.resize(static_cast<std::size_t>(used));
        return 0;
    }
}

int Os::set_attribute(int file, const std::string& name, const std::string& value) {
    return fsetxattr(file, name.c_str(), value.data(), value.size(), 0);
}

void Handle::reset() {
    if (number_ >= 0) close(number_);
    number_ = -1;
}

std::string Failure::reason() const { return note.empty() ? std::strerror(error) : note; }

}  // namespace files
