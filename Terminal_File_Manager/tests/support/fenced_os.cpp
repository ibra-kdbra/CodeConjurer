#include "support/fenced_os.hpp"

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

#include <algorithm>
#include <memory>

namespace test {
namespace {

std::string path_of(int file) {
    char target[4 * PATH_MAX];
    const ssize_t length = readlink(("/proc/self/fd/" + std::to_string(file)).c_str(), target, sizeof target);
    return length > 0 ? std::string(target, static_cast<std::size_t>(length)) : std::string();
}

}  // namespace

bool FencedOs::is_inside(const std::string& path) const {
    return std::any_of(allowed_.begin(), allowed_.end(), [&](const std::string& directory) {
        return path == directory || path.compare(0, directory.size() + 1, directory + "/") == 0;
    });
}

bool FencedOs::allows(int directory, const std::string& name) const {
    const std::size_t slash = name.rfind('/');
    std::string place;
    if (slash == std::string::npos) {
        place = directory == AT_FDCWD ? "" : path_of(directory);
    } else if (name[0] == '/') {
        const std::unique_ptr<char, decltype(&free)> real(realpath(name.substr(0, slash + 1).c_str(), nullptr), &free);
        place = real ? real.get() : "";
    }
    // Removed directories keep their path with an addition; nothing can be created in them.
    if (is_inside(place)) return true;
    errno = EACCES;
    return false;
}

int FencedOs::open_at(int directory, const std::string& name, int flags, mode_t mode) {
    if ((flags & (O_CREAT | O_TRUNC)) != 0 && !allows(directory, name)) return -1;
    const int file = SpecialOs::open_at(directory, name, flags, mode);
    // Only now it is known where all links on the way have led to.
    if (file < 0 || is_inside(path_of(file))) return file;
    close(file);
    errno = EACCES;
    return -1;
}
int FencedOs::rename_over(int from, const std::string& old_name, int to, const std::string& new_name) {
    return allows(from, old_name) && allows(to, new_name) ? SpecialOs::rename_over(from, old_name, to, new_name) : -1;
}
int FencedOs::rename_if_free(int from, const std::string& old_name, int to, const std::string& new_name) {
    return allows(from, old_name) && allows(to, new_name) ? SpecialOs::rename_if_free(from, old_name, to, new_name) : -1;
}
int FencedOs::remove(int directory, const std::string& name, bool is_directory) {
    return allows(directory, name) ? SpecialOs::remove(directory, name, is_directory) : -1;
}
int FencedOs::make_directory(int directory, const std::string& name, mode_t mode) {
    return allows(directory, name) ? SpecialOs::make_directory(directory, name, mode) : -1;
}
int FencedOs::make_pipe(int directory, const std::string& name, mode_t mode) {
    return allows(directory, name) ? SpecialOs::make_pipe(directory, name, mode) : -1;
}
int FencedOs::make_link(const std::string& target, int directory, const std::string& name) {
    return allows(directory, name) ? SpecialOs::make_link(target, directory, name) : -1;
}
int FencedOs::add_name(int from, const std::string& old_name, int to, const std::string& new_name) {
    return allows(from, old_name) && allows(to, new_name) ? SpecialOs::add_name(from, old_name, to, new_name) : -1;
}
int FencedOs::set_mode_at(int directory, const std::string& name, mode_t mode) {
    return allows(directory, name) ? SpecialOs::set_mode_at(directory, name, mode) : -1;
}
int FencedOs::set_owner_at(int directory, const std::string& name, uid_t user, gid_t group) {
    return allows(directory, name) ? SpecialOs::set_owner_at(directory, name, user, group) : -1;
}
int FencedOs::set_times_at(int directory, const std::string& name, const struct stat& like) {
    return allows(directory, name) ? SpecialOs::set_times_at(directory, name, like) : -1;
}

}  // namespace test
