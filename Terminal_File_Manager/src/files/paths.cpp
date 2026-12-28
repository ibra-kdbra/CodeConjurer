#include "files/paths.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <vector>

namespace files {
namespace {

#ifdef O_PATH
constexpr int only_as_place = O_PATH;
#else
constexpr int only_as_place = O_RDONLY;
#endif

int open_part(Os& os, int directory, const std::string& path) {
    const int file = os.open_at(directory, path, O_RDONLY | O_DIRECTORY);
    if (file >= 0 || errno != EACCES) return file;
    const int place = os.open_at(directory, path, only_as_place | O_DIRECTORY);
    struct stat inside {};
    if (place >= 0 && os.stat_at(place, ".", inside, false) != 0) {  // may not even be entered
        const int error = errno;
        os.close_file(place);
        errno = error;
        return -1;
    }
    return place;
}

}  // namespace

std::string join(const std::string& directory, const std::string& name) {
    if (directory.empty()) return name;
    return directory.back() == '/' ? directory + name : directory + "/" + name;
}

std::string parent_of(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    if (slash == std::string::npos) return ".";
    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

std::string normalized(const std::string& path) {
    std::vector<std::string> parts;
    for (std::size_t begin = 0; begin < path.size();) {
        const std::size_t end = std::min(path.find('/', begin), path.size());
        const std::string part = path.substr(begin, end - begin);
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        begin = end + 1;
    }
    std::string result;
    for (const std::string& part : parts) result += "/" + part;
    return result.empty() ? "/" : result;
}

std::string with_tilde(const std::string& path, const std::string& home) {
    if (home.size() < 2 || path.compare(0, home.size(), home) != 0) return path;
    if (path.size() == home.size()) return "~";
    return path[home.size()] == '/' ? "~" + path.substr(home.size()) : path;
}

std::string without_tilde(const std::string& path, const std::string& home) {
    if (path.empty() || path[0] != '~' || home.empty() || (path.size() > 1 && path[1] != '/')) return path;
    return home + path.substr(1);
}

Handle open_below(Os& os, int directory, const std::string& name) {
    Handle handle(open_part(os, directory, name));
    if (!handle) throw Failure{name, errno, {}};
    return handle;
}

Handle open_directory(Os& os, const std::string& path) {
    // Taken in pieces that the system accepts, each relative to the one before.
    constexpr std::size_t longest = PATH_MAX - 1;
    Handle place;
    std::size_t begin = 0;
    for (;;) {
        std::size_t end = path.size();
        if (end - begin > longest) {
            end = path.rfind('/', begin + longest - 1);
            if (end == std::string::npos || end <= begin) throw Failure{path, ENAMETOOLONG, {}};
        }
        std::string part = path.substr(begin, end - begin);
        if (part.empty()) part = begin == 0 ? "/" : ".";
        Handle next(open_part(os, place ? place.get() : AT_FDCWD, part));
        if (!next) throw Failure{path, errno, {}};
        place = std::move(next);
        if (end == path.size()) return place;
        begin = end + 1;
    }
}

void require_entering(Os& os, int directory, const std::string& path) {
    struct stat inside {};
    if (os.stat_at(directory, ".", inside, false) != 0) throw Failure{path, errno, {}};
}

bool is_inside(Os& os, int inner, dev_t device, ino_t number) {
    struct stat now {};
    if (os.stat_file(inner, now) != 0) return false;
    Handle place;
    for (;;) {
        if (now.st_dev == device && now.st_ino == number) return true;
        Handle parent(os.open_at(place ? place.get() : inner, "..", only_as_place | O_DIRECTORY));
        struct stat above {};
        if (!parent || os.stat_file(parent.get(), above) != 0) return false;
        if (above.st_dev == now.st_dev && above.st_ino == now.st_ino) return false;  // the root
        now = above;
        place = std::move(parent);
    }
}

}  // namespace files
