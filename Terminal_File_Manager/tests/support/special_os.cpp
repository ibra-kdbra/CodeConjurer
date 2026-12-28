#include "support/special_os.hpp"

#include "term/text.hpp"

namespace test {

using files::Os;

bool SpecialOs::fails(const char* call) {
    const int number = ++calls;
    if (before_call) before_call(number);
    last_call_ = call;
    if (number != fail_at && broken.count(call) == 0) return false;
    errno = error;
    return true;
}

bool SpecialOs::crosses(int from, int to) {
    struct stat a {};
    struct stat b {};
    return directories_are_file_systems && Os::stat_file(from, a) == 0 && Os::stat_file(to, b) == 0 && a.st_ino != b.st_ino;
}

std::string SpecialOs::real_name(int directory, const std::string& name) {
    std::vector<std::string> names;
    if (!ignores_case || name.find('/') != std::string::npos || Os::list(directory, names) != 0) return name;
    for (const std::string& known : names) {
        if (term::fold_case(known) == term::fold_case(name)) return known;
    }
    return name;
}

int SpecialOs::open_at(int directory, const std::string& name, int flags, mode_t mode) {
    if (before_open) before_open(name);
    return fails("open") ? -1 : Os::open_at(directory, real_name(directory, name), flags, mode);
}
int SpecialOs::close_file(int file) {
    const bool failed = fails("close");
    const int result = Os::close_file(file);
    if (failed) errno = error;
    return failed ? -1 : result;
}
ssize_t SpecialOs::read_some(int file, char* buffer, std::size_t size) {
    return fails("read") ? -1 : Os::read_some(file, buffer, size);
}
ssize_t SpecialOs::write_some(int file, const char* buffer, std::size_t size) {
    if (fails("write")) return -1;
    if (!damages_what_is_written || size == 0) return Os::write_some(file, buffer, size);
    std::string damaged(buffer, size);
    damaged[0] ^= 1;
    return Os::write_some(file, damaged.data(), size);
}
off_t SpecialOs::seek(int file, off_t offset, int whence) { return fails("seek") ? -1 : Os::seek(file, offset, whence); }
int SpecialOs::set_size(int file, off_t size) { return fails("truncate") ? -1 : Os::set_size(file, size); }
int SpecialOs::sync(int) { return fails("sync") ? -1 : 0; }  // waiting for a real disk would prove nothing
int SpecialOs::stat_at(int directory, const std::string& name, struct stat& result, bool follow) {
    if (fails("stat") || Os::stat_at(directory, real_name(directory, name), result, follow) != 0) return -1;
    if (!mounted.empty() && name == mounted) result.st_dev += 1000;
    return 0;
}
int SpecialOs::stat_file(int file, struct stat& result) {
    if (fails("fstat") || Os::stat_file(file, result) != 0) return -1;
    if (coarse_times) {
        for (timespec* time : {&result.st_mtim, &result.st_ctim}) *time = {time->tv_sec / 2 * 2, 0};
    }
    return 0;
}
int SpecialOs::list(int directory, std::vector<std::string>& names) {
    return fails("list") ? -1 : Os::list(directory, names);
}
ssize_t SpecialOs::read_link(int directory, const std::string& name, char* buffer, std::size_t size) {
    return fails("readlink") ? -1 : Os::read_link(directory, name, buffer, size);
}
int SpecialOs::rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name) {
    if (fails("rename")) return -1;
    if (no_exclusive_rename) {
        errno = EINVAL;
        return -1;
    }
    if (crosses(from, to)) {
        errno = EXDEV;
        return -1;
    }
    struct stat info {};
    if (ignores_case && Os::stat_at(to, real_name(to, new_name), info, false) == 0) {
        errno = EEXIST;
        return -1;
    }
    return Os::rename_if_free(from, old_name, to, new_name);
}
int SpecialOs::rename_over(int from, const std::string& old_name, int to, const std::string& new_name) {
    if (fails("rename")) return -1;
    if (crosses(from, to)) {
        errno = EXDEV;
        return -1;
    }
    return Os::rename_over(from, old_name, to, new_name);
}
int SpecialOs::remove(int directory, const std::string& name, bool is_directory) {
    return fails("remove") ? -1 : Os::remove(directory, name, is_directory);
}
int SpecialOs::make_directory(int directory, const std::string& name, mode_t mode) {
    return fails("mkdir") ? -1 : Os::make_directory(directory, name, mode);
}
int SpecialOs::make_pipe(int directory, const std::string& name, mode_t mode) {
    return fails("mkfifo") ? -1 : Os::make_pipe(directory, name, mode);
}
int SpecialOs::make_link(const std::string& target, int directory, const std::string& name) {
    return fails("symlink") ? -1 : Os::make_link(target, directory, name);
}
int SpecialOs::add_name(int from, const std::string& old_name, int to, const std::string& new_name) {
    if (fails("link")) return -1;
    if (no_hard_links || crosses(from, to)) {
        errno = no_hard_links ? EPERM : EXDEV;
        return -1;
    }
    return Os::add_name(from, old_name, to, new_name);
}
int SpecialOs::may_change(int directory) { return fails("access") ? -1 : Os::may_change(directory); }
int SpecialOs::get_attribute(int file, const std::string& name, std::string& value) {
    return fails("getxattr") ? -1 : Os::get_attribute(file, name, value);
}
int SpecialOs::set_attribute(int file, const std::string& name, const std::string& value) {
    return fails("setxattr") ? -1 : Os::set_attribute(file, name, value);
}
int SpecialOs::set_owner(int file, uid_t user, gid_t group) {
    if (cannot_give_away) errno = EPERM;
    return cannot_give_away ? -1 : Os::set_owner(file, user, group);
}
int SpecialOs::set_mode(int file, mode_t mode) { return fails("chmod") ? -1 : Os::set_mode(file, mode); }
int SpecialOs::set_times(int file, const struct stat& like) { return fails("utime") ? -1 : Os::set_times(file, like); }

}  // namespace test
