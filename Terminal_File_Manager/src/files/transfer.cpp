#include "files/transfer.hpp"

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string_view>
#include <utility>

#include "files/entry.hpp"
#include "files/paths.hpp"

namespace files {
namespace {

constexpr std::size_t block_size = 1024 * 1024;

[[noreturn]] void fail(const std::string& entry) { throw Failure{entry, errno, {}}; }

Seen seen(const struct stat& info) { return {info.st_dev, info.st_ino, info.st_size, info.st_mtim}; }

// Some file systems have no permissions or no times that could be set. The content is worth more than these.
bool is_unknown_there(int error) { return error == ENOTSUP || error == ENOSYS || error == EPERM; }

// The way from a directory down into a tree. However deep the tree is, only the lowest levels keep their handles; the
// others are opened again from below when they are needed.
class Descent {
public:
    Descent(Os& os, int start) : os_(os), start_(start) {}

    int top() const { return levels_.empty() ? start_ : levels_.back().handle.get(); }
    dev_t device() const { return levels_.back().device; }

    void enter(const std::string& name, const std::string& shown) {
        Level level;
        level.handle = Handle(os_.open_at(top(), name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
        struct stat info {};
        if (!level.handle || os_.stat_file(level.handle.get(), info) != 0) fail(shown);
        level.device = info.st_dev;
        level.number = info.st_ino;
        levels_.push_back(std::move(level));
        if (levels_.size() > open_levels) levels_[levels_.size() - 1 - open_levels].handle.reset();
    }

    void leave(const std::string& shown) {
        const Level below = std::move(levels_.back());
        levels_.pop_back();
        if (levels_.empty() || levels_.back().handle) return;
        Handle handle(os_.open_at(below.handle.get(), "..", O_RDONLY | O_DIRECTORY));
        struct stat info {};
        if (!handle || os_.stat_file(handle.get(), info) != 0) fail(shown);
        if (info.st_dev != levels_.back().device || info.st_ino != levels_.back().number) {
            throw Failure{shown, 0, "a directory was moved by another program"};
        }
        levels_.back().handle = std::move(handle);
    }

private:
    static constexpr std::size_t open_levels = 32;
    struct Level {
        Handle handle;
        dev_t device = 0;
        ino_t number = 0;
    };
    Os& os_;
    int start_;
    std::vector<Level> levels_;
};

// One level of a tree with the entries that have not been visited yet.
struct Open {
    std::string name;  // in the source
    std::string shown;
    struct stat info {};
    std::vector<std::string> names;
    std::size_t next = 0;
};

}  // namespace

std::string temporary_name() {
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::random_device random;
    std::string name = ".tfm-";
    for (int index = 0; index < 12; ++index) name += letters[random() % (sizeof letters - 1)];
    return name;
}

Amount Transfer::measure(int directory, const std::string& name) {
    Amount amount;
    struct stat info {};
    if (os_.stat_at(directory, name, info, false) != 0) fail(name);
    amount.entries = 1;
    if (S_ISREG(info.st_mode)) amount.bytes = static_cast<std::uint64_t>(info.st_size);
    if (!S_ISDIR(info.st_mode)) return amount;

    Descent descent(os_, directory);
    std::vector<Open> open;
    const auto enter = [&](const std::string& entry) {
        try {
            descent.enter(entry, entry);
        } catch (const Failure&) {
            return;
        }
        Open level;
        os_.list(descent.top(), level.names);
        open.push_back(std::move(level));
    };
    enter(name);
    while (!open.empty()) {
        check_cancelled();
        Open& level = open.back();
        if (level.next == level.names.size()) {
            open.pop_back();
            descent.leave(name);
            continue;
        }
        const std::string entry = level.names[level.next++];
        if (os_.stat_at(descent.top(), entry, info, false) != 0) continue;
        ++amount.entries;
        if (S_ISREG(info.st_mode)) amount.bytes += static_cast<std::uint64_t>(info.st_size);
        if (S_ISDIR(info.st_mode)) enter(entry);
    }
    return amount;
}

int Transfer::rename_into_place(int from, const std::string& name, int to, const std::string& new_name,
                                MakeRoom& make_room) {
    if (os_.rename_exclusive(from, name, to, new_name) == 0) return 0;
    if (errno != EEXIST || !make_room) return -1;
    std::exchange(make_room, {})();
    return os_.rename_exclusive(from, name, to, new_name);
}

void Transfer::copy(int from, const std::string& name, int to, const std::string& new_name, MakeRoom make_room) {
    const std::string temporary = copy_to_temporary(from, name, to, false);
    struct stat made {};
    if (os_.stat_at(to, temporary, made, false) != 0 && errno == ENOENT) return;  // a socket or device, left out
    finish(to, temporary, new_name, make_room);
}

// Gives the finished copy its name.
void Transfer::finish(int directory, const std::string& temporary, const std::string& new_name, MakeRoom& make_room) {
    try {
        if (rename_into_place(directory, temporary, directory, new_name, make_room) != 0) fail(new_name);
    } catch (...) {
        clean_up(directory, temporary);
        throw;
    }
}

void Transfer::move(int from, const std::string& name, int to, const std::string& new_name, MakeRoom make_room) {
    if (rename_into_place(from, name, to, new_name, make_room) == 0) {
        ++progress_.entries;
        return;
    }
    if (errno != EXDEV) fail(name);

    // What would prevent the removal is found out before a long copy.
    remove_tree(from, name, Removal::original, true, nullptr);
    const std::string temporary = copy_to_temporary(from, name, to, true);
    finish(to, temporary, new_name, make_room);

    // From here on the copy is complete and has its name. Cancelling now would leave two halves.
    removed_ = 0;
    try {
        // The new name has to be on the disk as well. A directory that may not be read cannot be asked for this.
        const Handle place(os_.open_at(to, ".", O_RDONLY | O_DIRECTORY));
        if (place ? os_.sync(place.get()) != 0 && errno != EINVAL : errno != EACCES) fail(new_name);

        std::vector<Seen> originals;
        originals.reserve(copied_.size());
        for (const Copied& entry : copied_) originals.push_back(entry.original);
        for (const bool pretend : {true, false}) remove_tree(from, name, Removal::original, pretend, &originals);
    } catch (Failure& failure) {
        if (removed_ > 0) {
            failure.note = failure.reason() + "; the copy is complete, the original was removed only in part";
        } else if (!withdraw(to, new_name)) {
            failure.note = failure.reason() + "; the original and the copy are both there";
        }
        throw;
    }
}

void Transfer::remove(int directory, const std::string& name) {
    for (const bool pretend : {true, false}) remove_tree(directory, name, Removal::original, pretend, nullptr);
}

std::string Transfer::copy_to_temporary(int from, const std::string& name, int to, bool for_move) {
    const std::string temporary = temporary_name();
    try {
        copy_tree(from, name, to, temporary, for_move);
    } catch (...) {
        clean_up(to, temporary);
        throw;
    }
    return temporary;
}

void Transfer::copy_tree(int from, const std::string& name, int to, const std::string& new_name, bool for_move) {
    Descent source(os_, from);
    Descent target(os_, to);
    std::vector<Open> open;
    struct stat made {};
    std::optional<Seen> highest;  // the directory that is made here

    const auto visit = [&](const std::string& entry, const std::string& copy, const std::string& shown) {
        check_cancelled();
        struct stat info {};
        if (os_.stat_at(source.top(), entry, info, false) != 0) fail(shown);
        if (!S_ISDIR(info.st_mode)) {
            copy_leaf(source.top(), entry, info, target.top(), copy, shown, for_move);
            if (for_move) {
                if (os_.stat_at(target.top(), copy, made, false) != 0) fail(shown);
                copied_.push_back({seen(info), seen(made)});
            }
            ++progress_.entries;
            return;
        }
        // The target can lie inside of the source although no path says so: a directory may be mounted a second time, or
        // moved by another program. Without this the copy would contain itself again and again.
        if (highest && highest->device == info.st_dev && highest->number == info.st_ino) {
            throw Failure{shown, 0, "a directory cannot be put into itself"};
        }
        if (os_.make_directory(target.top(), copy, 0700) != 0) fail(shown);
        source.enter(entry, shown);
        target.enter(copy, shown);
        if (os_.stat_file(target.top(), made) != 0) fail(shown);
        if (!highest) highest = seen(made);
        if (for_move) copied_.push_back({seen(info), seen(made)});
        Open level;
        level.name = entry;
        level.shown = shown;
        level.info = info;
        if (os_.list(source.top(), level.names) != 0) fail(shown);
        open.push_back(std::move(level));
    };

    visit(name, new_name, name);
    while (!open.empty()) {
        Open& level = open.back();
        if (level.next < level.names.size()) {
            const std::string entry = level.names[level.next++];
            visit(entry, entry, join(level.shown, entry));
            continue;
        }
        // The permissions come last: a directory without the permission to write could not be filled.
        adopt(target.top(), source.top(), level.info, level.shown);
        if (for_move && os_.sync(target.top()) != 0 && errno != EINVAL) fail(level.shown);
        ++progress_.entries;
        const std::string shown = level.shown;
        open.pop_back();
        source.leave(shown);
        target.leave(shown);
    }
}

void Transfer::copy_leaf(int from, const std::string& name, const struct stat& info, int to, const std::string& new_name,
                         const std::string& shown, bool for_move) {
    if (S_ISLNK(info.st_mode)) {
        char target[PATH_MAX];
        const ssize_t length = os_.read_link(from, name, target, sizeof target);
        if (length < 0) fail(shown);
        if (os_.make_link(std::string(target, static_cast<std::size_t>(length)), to, new_name) != 0) fail(shown);
        os_.set_owner_at(to, new_name, info.st_uid, info.st_gid);
        os_.set_times_at(to, new_name, info);
        return;
    }
    if (S_ISFIFO(info.st_mode)) {
        if (os_.make_pipe(to, new_name, info.st_mode & 0777) != 0) fail(shown);
        os_.set_owner_at(to, new_name, info.st_uid, info.st_gid);
        if (os_.set_mode_at(to, new_name, info.st_mode & 07777) != 0) {
            if (!is_unknown_there(errno)) fail(shown);
            not_kept_.push_back(shown);
        }
        os_.set_times_at(to, new_name, info);
        return;
    }
    if (!S_ISREG(info.st_mode)) {
        if (for_move) {
            throw Failure{shown, 0, "sockets and devices cannot be moved to another file system"};
        }
        left_out_.push_back(shown);
        return;
    }

    const Handle source(os_.open_at(from, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY));
    if (!source) fail(shown);
    struct stat opened {};
    if (os_.stat_file(source.get(), opened) != 0) fail(shown);
    if (opened.st_dev != info.st_dev || opened.st_ino != info.st_ino) {
        throw Failure{shown, 0, "the file was replaced by another program"};
    }
    Handle target(os_.open_at(to, new_name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600));
    if (!target) fail(shown);
    copy_content(source.get(), target.get(), shown);
    if (for_move) compare_content(source.get(), target.get(), shown);
    adopt(target.get(), source.get(), info, shown);
    // An error while writing may be reported only here, and an original must not go before its copy is on the disk.
    if (for_move && os_.sync(target.get()) != 0 && errno != EINVAL) fail(shown);
    // Some file systems on a network notice only at the end that there is no space.
    if (os_.close_file(target.release()) != 0 && errno != EINTR) fail(shown);
}

void Transfer::copy_content(int from, int to, const std::string& shown) {
    buffer_.resize(block_size);
    const auto copy_until = [&](off_t position, std::optional<off_t> end) {
        // Without an end up to the end of the file.
        for (;;) {
            check_cancelled();
            std::size_t wanted = buffer_.size();
            if (end) wanted = static_cast<std::size_t>(std::min<off_t>(*end - position, static_cast<off_t>(wanted)));
            if (wanted == 0) return position;
            const ssize_t count = os_.read_some(from, buffer_.data(), wanted);
            if (count < 0) fail(shown);
            if (count == 0) return position;
            for (ssize_t written = 0; written < count;) {
                const ssize_t part = os_.write_some(to, buffer_.data() + written, static_cast<std::size_t>(count - written));
                if (part < 0) fail(shown);
                written += part;
            }
            position += count;
            progress_.bytes += static_cast<std::uint64_t>(count);
        }
    };

    // Holes stay holes, otherwise a sparse file of 100 GB would fill the disk.
    struct stat info {};
    if (os_.stat_file(from, info) != 0) fail(shown);
    const bool has_holes = info.st_blocks < info.st_size / 512;
#if defined(SEEK_DATA) && defined(SEEK_HOLE)
    if (has_holes && os_.seek(from, 0, SEEK_HOLE) >= 0) {
        for (off_t position = 0;;) {
            const off_t data = os_.seek(from, position, SEEK_DATA);
            if (data < 0 && errno == ENXIO) break;  // only a hole is left
            const off_t hole = data < 0 ? -1 : os_.seek(from, data, SEEK_HOLE);
            if (hole < 0 || os_.seek(from, data, SEEK_SET) < 0 || os_.seek(to, data, SEEK_SET) < 0) fail(shown);
            progress_.bytes += static_cast<std::uint64_t>(data - position);
            if (copy_until(data, hole) < hole) break;  // the file has become shorter
            position = hole;
        }
        if (os_.stat_file(from, info) != 0 || os_.set_size(to, info.st_size) != 0) fail(shown);
        return;
    }
#endif
    if (os_.seek(from, 0, SEEK_SET) < 0) fail(shown);
    copy_until(0, std::nullopt);
}

void Transfer::compare_content(int from, int with, const std::string& shown) {
    if (os_.seek(from, 0, SEEK_SET) < 0 || os_.seek(with, 0, SEEK_SET) < 0) fail(shown);
    buffer_.resize(block_size);
    other_buffer_.resize(block_size);
    const auto fill = [&](int file, std::vector<char>& buffer) {
        std::size_t used = 0;
        while (used < buffer.size()) {
            const ssize_t count = os_.read_some(file, buffer.data() + used, buffer.size() - used);
            if (count < 0) fail(shown);
            if (count == 0) break;
            used += static_cast<std::size_t>(count);
        }
        return used;
    };
    for (;;) {
        check_cancelled();
        const std::size_t size = fill(from, buffer_);
        if (fill(with, other_buffer_) != size || std::memcmp(buffer_.data(), other_buffer_.data(), size) != 0) {
            throw Failure{shown, 0, "the copy differs from the original"};
        }
        if (size < buffer_.size()) return;
    }
}

// Gives the copy owner, attributes, permissions and times of the original.
void Transfer::adopt(int file, int from, const struct stat& info, const std::string& shown) {
    mode_t mode = info.st_mode & 07777;
    // Only root may give files away. Without the owner the bits that lend his rights must not stay either.
    bool same_owner = true;
    if (os_.set_owner(file, info.st_uid, info.st_gid) != 0) {
        struct stat now {};
        same_owner = os_.stat_file(file, now) == 0 && now.st_uid == info.st_uid && now.st_gid == info.st_gid;
        if (!same_owner) mode &= 01777;
    }
    // Before the permissions, because these may forbid it.
    bool complete = copy_attributes(from, file, same_owner);
    const auto check = [&](int result) {
        if (result == 0) return;
        if (!is_unknown_there(errno)) fail(shown);
        complete = false;
    };
    check(os_.set_mode(file, mode));
    check(os_.set_times(file, info));
    if (!complete) not_kept_.push_back(shown);
}

// Returns false if something that belongs to the user was not taken over.
bool Transfer::copy_attributes(int from, int to, bool same_owner) {
    std::vector<std::string> names;
    if (os_.list_attributes(from, names) != 0) return is_unknown_there(errno);
    const auto begins_with = [](const std::string& name, std::string_view start) {
        return name.compare(0, start.size(), start) == 0;
    };
    bool complete = true;
    std::string value;
    for (const std::string& name : names) {
        // Capabilities lend rights as well.
        if (!same_owner && begins_with(name, "security.")) continue;
        if (os_.get_attribute(from, name, value) == 0) {
            if (os_.set_attribute(to, name, value) == 0) continue;
        } else if (errno == ENODATA) {
            continue;  // removed in the meantime
        }
        // The others, for example labels for the security of the system, belong to the place and not to the file.
        if (begins_with(name, "user.") || begins_with(name, "system.posix_acl")) complete = false;
    }
    return complete;
}

void Transfer::remove_tree(int directory, const std::string& name, Removal removal, bool pretend,
                           const std::vector<Seen>* only) {
    // Only the removal that the user has asked for can be cancelled. The end of a move and tidying up are completed.
    const bool may_be_cancelled = !only && removal == Removal::original;
    const auto check_permission = [&](int place, const std::string& shown) {
        if (pretend && removal == Removal::original && os_.may_change(place) != 0) fail(shown);
    };
    const auto removed_one = [&] {
        ++removed_;
        if (may_be_cancelled) ++progress_.entries;
    };
    // For a move: true if the entry still is the one in the list. What came later exists nowhere else and stays.
    std::vector<Seen> known;
    const auto before = [](const Seen& a, const Seen& b) {
        return a.device != b.device ? a.device < b.device : a.number < b.number;
    };
    if (only) {
        known = *only;
        std::sort(known.begin(), known.end(), before);
    }
    const auto may_remove = [&](const struct stat& info) {
        if (!only) return true;
        const Seen wanted = seen(info);
        const auto found = std::lower_bound(known.begin(), known.end(), wanted, before);
        if (found == known.end() || found->device != info.st_dev || found->number != info.st_ino) return false;
        if (S_ISDIR(info.st_mode)) return true;
        return found->size == wanted.size && found->changed.tv_sec == wanted.changed.tv_sec &&
               found->changed.tv_nsec == wanted.changed.tv_nsec;
    };

    struct stat around {};
    if (os_.stat_file(directory, around) != 0) fail(name);
    check_permission(directory, name);
    Descent descent(os_, directory);
    std::vector<Open> open;
    const auto visit = [&](const std::string& entry, const std::string& shown) {
        if (may_be_cancelled) check_cancelled();
        struct stat info {};
        if (os_.stat_at(descent.top(), entry, info, false) != 0) fail(shown);
        if (!may_remove(info)) throw Failure{shown, 0, "was changed by another program"};
        if (!S_ISDIR(info.st_mode)) {
            if (pretend) return;
            if (os_.remove(descent.top(), entry, false) != 0) fail(shown);
            removed_one();
            return;
        }
        if (info.st_dev != (open.empty() ? around.st_dev : descent.device())) {
            throw Failure{shown, 0, "another file system is mounted there"};
        }
        if (!pretend && removal == Removal::copy) os_.set_mode_at(descent.top(), entry, 0700);
        Open level;
        level.name = entry;
        level.shown = shown;
        descent.enter(entry, shown);
        // A directory of the same file system can be mounted there as well; it has the same number of the device.
        if (os_.is_mount_point(descent.top())) throw Failure{shown, 0, "another file system is mounted there"};
        if (os_.list(descent.top(), level.names) != 0) fail(shown);
        if (!level.names.empty()) check_permission(descent.top(), shown);
        open.push_back(std::move(level));
    };

    visit(name, name);
    while (!open.empty()) {
        Open& level = open.back();
        if (level.next < level.names.size()) {
            const std::string entry = level.names[level.next++];
            visit(entry, join(level.shown, entry));
            continue;
        }
        const std::string entry = level.name;
        const std::string shown = level.shown;
        open.pop_back();
        descent.leave(shown);
        if (pretend) continue;
        if (os_.remove(descent.top(), entry, true) != 0) fail(shown);
        removed_one();
    }
}

// Removes what is not finished. Its random name is known to nobody else.
void Transfer::clean_up(int directory, const std::string& temporary) noexcept {
    try {
        struct stat info {};
        if (os_.stat_at(directory, temporary, info, false) != 0) return;
        remove_tree(directory, temporary, Removal::copy, false, nullptr);
    } catch (...) {
        // Nothing more can be done; the name shows what it is.
    }
}

// Takes a finished copy away again. Its name is public, so it stays if another program has changed anything in it; then
// the result is false.
bool Transfer::withdraw(int directory, const std::string& name) noexcept {
    try {
        std::vector<Seen> made;
        made.reserve(copied_.size());
        for (const Copied& entry : copied_) made.push_back(entry.made);
        for (const bool pretend : {true, false}) remove_tree(directory, name, Removal::copy, pretend, &made);
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace files
