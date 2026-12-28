#include "files/trash.hpp"

#include <limits.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <memory>

#include "files/paths.hpp"
#include "term/text.hpp"

namespace files {
namespace {

constexpr const char* note_ending = ".trashinfo";

// Creates a directory and those above it, readable only for the user, as the specification of the base directories says.
void make_directories(Os& os, const std::string& path) {
    if (path.empty() || path == "/") return;
    struct stat info {};
    if (os.stat_at(AT_FDCWD, path, info, true) == 0) return;
    make_directories(os, parent_of(path));
    if (os.make_directory(AT_FDCWD, path, 0700) != 0 && errno != EEXIST) throw Failure{path, errno, {}};
}

std::string now_text() {
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    char buffer[64];
    const std::size_t length = strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%S", &local);
    return std::string(buffer, length);
}

// The name in the trash with room for the ending of the note: names may have 255 bytes at most.
std::string name_in_trash(const std::string& name, int attempt) {
    const std::string number = attempt == 1 ? std::string() : "." + std::to_string(attempt);
    std::size_t length = std::min<std::size_t>(name.size(), 255 - std::string(note_ending).size() - number.size());
    while (length > 0 && length < name.size() && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80) --length;
    return name.substr(0, length) + number;
}

}  // namespace

std::string percent_encoded(const std::string& path) {
    static const char digits[] = "0123456789ABCDEF";
    std::string text;
    for (const char c : path) {
        const auto byte = static_cast<unsigned char>(c);
        const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
                           byte == '/' || byte == '-' || byte == '.' || byte == '_' || byte == '~';
        if (plain) {
            text += c;
        } else {
            text += '%';
            text += digits[byte >> 4];
            text += digits[byte & 15];
        }
    }
    return text;
}

Trash::Place Trash::open_place(const std::string& path, const std::string& origin) {
    Place place;
    place.path = path;
    place.origin = origin;
    const auto open_part = [&](const std::string& part) {
        const std::string whole = join(path, part);
        if (os_.make_directory(AT_FDCWD, whole, 0700) != 0 && errno != EEXIST) throw Failure{whole, errno, {}};
        Handle handle(os_.open_at(AT_FDCWD, whole, O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
        if (!handle) throw Failure{whole, errno, {}};
        return handle;
    };
    place.files = open_part("files");
    place.info = open_part("info");
    return place;
}

// The highest directory that belongs to the same file system as `directory`, whose path without links is `real`.
std::string Trash::top_directory(int directory, const std::string& real) {
    std::string top = real;
    struct stat info {};
    if (os_.stat_file(directory, info) != 0) throw Failure{real, errno, {}};
    while (top != "/") {
        struct stat above {};
        if (os_.stat_at(AT_FDCWD, parent_of(top), above, true) != 0 || above.st_dev != info.st_dev) break;
        top = parent_of(top);
    }
    return top;
}

Trash::Place Trash::place_for(int directory, const std::string& path) {
    if (!home_.empty()) {
        make_directories(os_, home_);
        struct stat trash {};
        if (os_.stat_at(AT_FDCWD, home_, trash, true) != 0) throw Failure{home_, errno, {}};
        // The directory decides and not the entry: in file systems that consist of layers a file can have another number.
        struct stat around {};
        if (os_.stat_file(directory, around) != 0) throw Failure{path, errno, {}};
        if (trash.st_dev == around.st_dev) return open_place(home_, path);
    }

    char resolved[PATH_MAX];
    if (!realpath(path.c_str(), resolved)) throw Failure{path, errno, {}};
    const std::string real = resolved;
    const std::string top = top_directory(directory, real);
    // Relative to the top of the file system, which may be mounted at another place next time.
    const std::string origin = real == top ? std::string() : real.substr(top == "/" ? 1 : top.size() + 1);
    const std::string user = std::to_string(geteuid());
    // A trash prepared by the administrator for all users. Anything else than a real directory with the sticky bit could
    // have been put there by another user to get at the files.
    const std::string shared = join(top, ".Trash");
    struct stat info {};
    if (os_.stat_at(AT_FDCWD, shared, info, false) == 0 && S_ISDIR(info.st_mode) && (info.st_mode & S_ISVTX)) {
        const std::string own = join(shared, user);
        if ((os_.make_directory(AT_FDCWD, own, 0700) == 0 || errno == EEXIST) &&
            os_.stat_at(AT_FDCWD, own, info, false) == 0 && S_ISDIR(info.st_mode) && info.st_uid == geteuid()) {
            return open_place(own, origin);
        }
    }
    const std::string own = join(top, ".Trash-" + user);
    if (os_.make_directory(AT_FDCWD, own, 0700) != 0 && errno != EEXIST) throw Failure{own, errno, {}};
    if (os_.stat_at(AT_FDCWD, own, info, false) != 0) throw Failure{own, errno, {}};
    if (!S_ISDIR(info.st_mode) || info.st_uid != geteuid()) throw Failure{own, 0, "does not belong to this user"};
    return open_place(own, origin);
}

Trashed Trash::put(int directory, const std::string& path, const std::string& name) {
    struct stat entry {};
    if (os_.stat_at(directory, name, entry, false) != 0) throw Failure{name, errno, {}};

    Place place;
    try {
        if (home_.empty() && path.empty()) throw Failure{name, 0, "there is no home directory"};
        place = place_for(directory, path);
    } catch (const Failure& failure) {
        throw Failure{name, EXDEV, "there is no trash that can be used (" + failure.entry + ": " + failure.reason() + ")"};
    }
    struct stat trash {};
    struct stat around {};
    if (os_.stat_file(place.files.get(), trash) == 0 && os_.stat_file(directory, around) == 0 &&
        trash.st_dev == around.st_dev && trash.st_ino == around.st_ino) {
        throw Failure{name, 0, "is in the trash already"};
    }
    if (S_ISDIR(entry.st_mode) && is_inside(os_, place.files.get(), entry.st_dev, entry.st_ino)) {
        throw Failure{name, 0, "contains the trash itself"};
    }

    const std::string origin = join(place.origin, name);
    const std::string content = "[Trash Info]\nPath=" + percent_encoded(origin) + "\nDeletionDate=" + now_text() + "\n";

    for (int attempt = 1;; ++attempt) {
        // The note comes first: creating it reserves the name, also against other programs.
        const std::string chosen = name_in_trash(name, attempt);
        const std::string note = chosen + note_ending;
        const int file = os_.open_at(place.info.get(), note, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (file < 0 && errno == EEXIST) continue;
        if (file < 0) throw Failure{name, errno, {}};
        std::size_t written = 0;
        while (written < content.size()) {
            const ssize_t count = os_.write_some(file, content.data() + written, content.size() - written);
            if (count < 0) break;
            written += static_cast<std::size_t>(count);
        }
        const int write_error = written < content.size() ? errno : 0;
        const int close_error = os_.close_file(file) != 0 ? errno : 0;
        const int note_error = write_error != 0 ? write_error : close_error;
        if (note_error == 0 && os_.rename_exclusive(directory, name, place.files.get(), chosen) == 0) {
            return {join(place.path, "files"), chosen, join(join(place.path, "info"), note)};
        }
        const int error = note_error != 0 ? note_error : errno;
        os_.remove(place.info.get(), note, false);
        if (note_error == 0 && error == EEXIST) continue;  // something without a note has this name
        // The same device number is no guarantee: a directory may be mounted a second time.
        if (error == EXDEV) throw Failure{name, EXDEV, "there is no trash that can be used"};
        throw Failure{name, error, {}};
    }
}

void Trash::forget(const Trashed& trashed) { os_.remove(AT_FDCWD, trashed.note, false); }

}  // namespace files
