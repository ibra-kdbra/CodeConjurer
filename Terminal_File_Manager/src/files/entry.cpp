#include "files/entry.hpp"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <string_view>

namespace files {

Kind kind_of(mode_t mode) {
    if (S_ISREG(mode)) return Kind::file;
    if (S_ISDIR(mode)) return Kind::directory;
    if (S_ISLNK(mode)) return Kind::link;
    if (S_ISFIFO(mode)) return Kind::pipe;
    if (S_ISSOCK(mode)) return Kind::socket;
    if (S_ISBLK(mode) || S_ISCHR(mode)) return Kind::device;
    return Kind::unknown;
}

Entry examine(Os& os, int directory, const std::string& name) {
    Entry entry;
    entry.name = name;
    struct stat info {};
    if (os.stat_at(directory, name, info, false) != 0) {
        entry.error = errno;
        return entry;
    }
    entry.kind = kind_of(info.st_mode);
    entry.mode = info.st_mode;
    entry.size = info.st_size > 0 ? static_cast<std::uint64_t>(info.st_size) : 0;
    entry.changed = info.st_mtim;
    entry.user = info.st_uid;
    entry.group = info.st_gid;
    entry.device = info.st_dev;
    entry.number = info.st_ino;
    if (entry.kind == Kind::link) {
        char target[PATH_MAX];
        const ssize_t length = os.read_link(directory, name, target, sizeof target);
        if (length > 0) entry.target.assign(target, static_cast<std::size_t>(length));
        // Fails also for links that point to themselves; that is a property of this entry and of no other.
        if (os.stat_at(directory, name, info, true) == 0) {
            entry.target_kind = kind_of(info.st_mode);
            entry.target_executable = S_ISREG(info.st_mode) && (info.st_mode & 0111) != 0;
        } else {
            entry.target_error = errno;
        }
    }
    return entry;
}

std::string sign_of(const Entry& entry) {
    switch (entry.kind) {
        case Kind::directory: return "/";
        case Kind::link: return entry.target_kind ? "@" : "@!";
        case Kind::pipe: return "|";
        case Kind::socket: return "=";
        case Kind::device: return "#";
        case Kind::unknown: return "?";
        case Kind::file: return entry.is_executable() ? "*" : "";
    }
    return {};
}

std::string target_problem(const Entry& entry) {
    return entry.target_error == ENOENT ? "missing" : Failure{{}, entry.target_error, {}}.reason();
}

std::string permissions_text(const Entry& entry) {
    if (entry.kind == Kind::unknown) return "??????????";
    std::string text = "----------";
    switch (entry.kind) {
        case Kind::directory: text[0] = 'd'; break;
        case Kind::link: text[0] = 'l'; break;
        case Kind::pipe: text[0] = 'p'; break;
        case Kind::socket: text[0] = 's'; break;
        case Kind::device: text[0] = S_ISBLK(entry.mode) ? 'b' : 'c'; break;
        default: break;
    }
    constexpr std::string_view letters = "rwxrwxrwx";
    for (std::size_t bit = 0; bit < 9; ++bit) {
        if (entry.mode & (0400U >> bit)) text[bit + 1] = letters[bit];
    }
    // The special bits share the place of the three x, a capital letter says that the x is missing.
    const auto special = [&](mode_t bit, std::size_t place, char letter) {
        if (entry.mode & bit) text[place] = text[place] == 'x' ? letter : static_cast<char>(letter - 'a' + 'A');
    };
    special(S_ISUID, 3, 's');
    special(S_ISGID, 6, 's');
    special(S_ISVTX, 9, 't');
    return text;
}

std::string size_text(std::uint64_t bytes) {
    if (bytes < 1000) return std::to_string(bytes);
    double value = static_cast<double>(bytes) / 1024;
    std::size_t unit = 0;
    constexpr std::string_view units = "KMGTPE";
    while (value >= 1023.5 && unit + 1 < units.size()) {
        value /= 1024;
        ++unit;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, value < 99.95 ? "%.1f%c" : "%.0f%c", value, units[unit]);
    return buffer;
}

std::string time_text(const timespec& time) {
    tm local{};
    if (!localtime_r(&time.tv_sec, &local)) return "?";
    char buffer[64];
    const std::size_t length = strftime(buffer, sizeof buffer, "%Y-%m-%d %H:%M", &local);
    return length > 0 ? std::string(buffer, length) : "?";
}

}  // namespace files
