#include "model/operations.hpp"

#include <algorithm>
#include <cerrno>
#include <exception>
#include <map>
#include <optional>
#include <utility>

#include "term/text.hpp"

namespace model {
namespace {

using files::Failure;

struct stat status_of(files::Os& os, int directory, const std::string& name) {
    struct stat info {};
    if (os.stat_at(directory, name, info, false) != 0) throw Failure{name, errno, {}};
    return info;
}

bool same_entry(const struct stat& a, const struct stat& b) { return a.st_dev == b.st_dev && a.st_ino == b.st_ino; }

}  // namespace

std::string numbered_name(const std::string& name, int number) {
    // The ending stays at the end, also a double one like .tar.gz, but not a dot in the middle of a sentence.
    std::size_t ending = name.size();
    for (int part = 0; part < 2; ++part) {
        const std::size_t dot = name.rfind('.', ending - 1);
        if (dot == std::string::npos || dot == 0 || ending < 2) break;
        const std::size_t length = ending - dot;
        const std::string_view text = std::string_view(name).substr(dot + 1, length - 1);
        const bool usual = !text.empty() && text.size() <= 5 &&
                           std::all_of(text.begin(), text.end(), [](unsigned char c) { return c > ' ' && c != '/'; });
        if (part == 1 && text != "tar") break;
        if (!usual) break;
        ending = dot;
    }
    const std::string addition = " (" + std::to_string(number) + ")";
    std::string stem = name.substr(0, ending);
    // Names may have 255 bytes at most.
    const std::size_t rest = addition.size() + name.size() - ending;
    if (stem.size() + rest > 255 && rest < 255) {
        std::size_t length = 255 - rest;
        while (length > 0 && (static_cast<unsigned char>(stem[length]) & 0xC0) == 0x80) --length;
        stem.resize(length);
    }
    return stem + addition + name.substr(ending);
}

Outcome Operations::perform(const Item& item) {
    Outcome outcome;
    try {
        switch (item.action) {
            case Action::rename:
            case Action::move:
            case Action::copy: put_somewhere(item, outcome); break;
            case Action::trash: {
                const struct stat entry = status_of(os_, item.from.handle->get(), item.name);
                const files::Trashed trashed = trash_.put(item.from.handle->get(), item.from.path, item.name);
                outcome.changes.push_back({Change::Kind::trashed, item.from.path, item.name, trashed.directory,
                                           trashed.name, trashed.note, entry.st_dev, entry.st_ino, 0});
                ++progress_.entries;
                break;
            }
            case Action::remove:
                if (item.number != 0) {
                    const struct stat now = status_of(os_, item.from.handle->get(), item.name);
                    if (now.st_dev != item.device || now.st_ino != item.number) {
                        throw Failure{item.name, 0, "was replaced by another program"};
                    }
                }
                files::Transfer(os_, progress_).remove(item.from.handle->get(), item.name);
                break;
        }
    } catch (const Failure& failure) {
        outcome.failure = failure;
        outcome.state = Outcome::State::failed;
        const bool can_be_taken = item.action != Action::trash && item.action != Action::remove;
        if (can_be_taken && failure.error == EEXIST && item.if_taken == IfTaken::ask) outcome.state = Outcome::State::taken;
        if (item.action == Action::trash && failure.error == EXDEV) outcome.state = Outcome::State::no_trash;
    } catch (const files::Cancelled&) {
        outcome.state = Outcome::State::cancelled;
    } catch (const std::exception& error) {  // for example no memory
        outcome.failure = {item.name, 0, error.what()};
        outcome.state = Outcome::State::failed;
    }
    return outcome;
}

void Operations::put_somewhere(const Item& item, Outcome& outcome) {
    const int from = item.from.handle->get();
    const int to = item.to.handle->get();
    const struct stat source = status_of(os_, from, item.name);
    struct stat from_directory {};
    struct stat to_directory {};
    if (os_.stat_file(from, from_directory) != 0) throw Failure{item.from.path, errno, {}};
    if (os_.stat_file(to, to_directory) != 0) throw Failure{item.to.path, errno, {}};

    if (same_entry(from_directory, to_directory) && item.name == item.new_name) {
        throw Failure{item.name, 0, "source and target are the same"};
    }
    if (S_ISDIR(source.st_mode) && files::is_inside(os_, to, source.st_dev, source.st_ino)) {
        throw Failure{item.name, 0, "a directory cannot be put into itself"};
    }

    struct stat target {};
    const bool taken = os_.stat_at(to, item.new_name, target, false) == 0;
    if (taken && item.action != Action::copy && same_entry(from_directory, to_directory) &&
        is_other_spelling(to, item.name, source, item.new_name)) {
        if (os_.rename_over(from, item.name, to, item.new_name) != 0) throw Failure{item.name, errno, {}};
        outcome.final_name = item.new_name;
        outcome.changes.push_back({Change::Kind::moved, item.from.path, item.name, item.to.path, item.new_name, {},
                                   source.st_dev, source.st_ino, 0});
        return;
    }
    // Asked before a long copy. That nothing is replaced does not depend on this check but on the last step.
    if (taken && item.if_taken == IfTaken::ask) throw Failure{item.new_name, EEXIST, {}};
    if (taken && item.if_taken == IfTaken::replace && S_ISDIR(target.st_mode) &&
        files::is_inside(os_, from, target.st_dev, target.st_ino)) {
        throw Failure{item.new_name, 0, "contains the entry that should replace it"};
    }

    if (item.action == Action::copy) {
        const files::Amount amount = files::Transfer(os_, progress_).measure(from, item.name);
        progress_.total_entries += amount.entries;
        progress_.total_bytes += amount.bytes;
    }
    if (!taken || item.if_taken != IfTaken::keep_both) return transfer(item, item.new_name, outcome);
    for (int number = 2;; ++number) {
        const std::string name = numbered_name(item.new_name, number);
        if (os_.stat_at(to, name, target, false) == 0) continue;
        try {
            return transfer(item, name, outcome);
        } catch (const Failure& failure) {
            if (failure.error != EEXIST) throw;  // taken in the meantime: the next number
        }
    }
}

void Operations::transfer(const Item& item, const std::string& new_name, Outcome& outcome) {
    const int from = item.from.handle->get();
    const int to = item.to.handle->get();
    std::optional<Change> replaced;
    files::Transfer::MakeRoom make_room;
    if (item.if_taken == IfTaken::replace) {
        make_room = [&] {
            const struct stat old = status_of(os_, to, new_name);
            files::Trashed trashed;
            try {
                trashed = trash_.put(to, item.to.path, new_name);
            } catch (Failure& failure) {
                failure.note = "cannot be replaced: " + failure.reason();
                failure.error = 0;
                throw;
            }
            replaced = Change{Change::Kind::trashed, item.to.path, new_name, trashed.directory, trashed.name,
                              trashed.note, old.st_dev, old.st_ino, 0};
        };
    }

    files::Transfer work(os_, progress_);
    try {
        if (item.action == Action::copy) {
            work.copy(from, item.name, to, new_name, make_room);
        } else {
            work.move(from, item.name, to, new_name, make_room);
        }
    } catch (...) {
        if (replaced) {
            try {
                take_back(*replaced, outcome.copied);
            } catch (const Failure&) {
                outcome.changes.push_back(*replaced);  // stays in the trash, and "u" can bring it back later
            }
        }
        throw;
    }
    if (replaced) outcome.changes.push_back(*replaced);
    outcome.left_out = work.left_out();
    outcome.not_kept = work.not_kept();
    outcome.copied = work.copied();

    struct stat now {};
    if (os_.stat_at(to, new_name, now, false) != 0) return;  // the only entry was left out
    outcome.final_name = new_name;
    if (item.action == Action::copy) {
        outcome.changes.push_back(created(item.to, new_name));
    } else {
        outcome.changes.push_back({Change::Kind::moved, item.from.path, item.name, item.to.path, new_name, {},
                                   now.st_dev, now.st_ino, 0});
    }
}

// On a file system that ignores case, "readme" also answers to "README". It is the same entry and not a second name for
// it (a hard link) if the directory does not list the new spelling.
bool Operations::is_other_spelling(int directory, const std::string& name, const struct stat& entry,
                                   const std::string& new_name) {
    struct stat found {};
    if (term::fold_case(name) != term::fold_case(new_name) || os_.stat_at(directory, new_name, found, false) != 0) return false;
    std::vector<std::string> names;
    if (!same_entry(entry, found) || os_.list(directory, names) != 0) return false;
    return std::find(names.begin(), names.end(), new_name) == names.end();
}

Change Operations::created(const files::Place& place, const std::string& name) {
    const struct stat info = status_of(os_, place.handle->get(), name);
    return {Change::Kind::created, {}, {}, place.path, name, {}, info.st_dev, info.st_ino, 0};
}

Outcome Operations::make_directory(const files::Place& place, const std::string& name) {
    Outcome outcome;
    try {
        if (os_.make_directory(place.handle->get(), name, 0777) != 0) throw Failure{name, errno, {}};
        outcome.final_name = name;
        outcome.changes.push_back(created(place, name));
    } catch (const Failure& failure) {
        outcome.state = Outcome::State::failed;
        outcome.failure = failure;
    }
    return outcome;
}

Outcome Operations::make_file(const files::Place& place, const std::string& name) {
    Outcome outcome;
    try {
        const int file = os_.open_at(place.handle->get(), name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0666);
        if (file < 0) throw Failure{name, errno, {}};
        os_.close_file(file);
        outcome.final_name = name;
        outcome.changes.push_back(created(place, name));
    } catch (const Failure& failure) {
        outcome.state = Outcome::State::failed;
        outcome.failure = failure;
    }
    return outcome;
}

Outcome Operations::set_permissions(const files::Place& place, const std::string& name, mode_t mode) {
    Outcome outcome;
    try {
        const struct stat info = status_of(os_, place.handle->get(), name);
        if (S_ISLNK(info.st_mode)) throw Failure{name, 0, "links have no permissions of their own"};
        if (os_.set_mode_at(place.handle->get(), name, mode) != 0) throw Failure{name, errno, {}};
        outcome.final_name = name;
        outcome.changes.push_back({Change::Kind::permissions, {}, {}, place.path, name, {}, info.st_dev, info.st_ino,
                                   static_cast<mode_t>(info.st_mode & 07777)});
    } catch (const Failure& failure) {
        outcome.state = Outcome::State::failed;
        outcome.failure = failure;
    }
    return outcome;
}

void Operations::take_back(const Change& change, std::vector<files::Copied>& copied) {
    const files::Handle now = files::open_directory(os_, change.new_directory);
    files::require_entering(os_, now.get(), change.new_directory);
    const struct stat entry = status_of(os_, now.get(), change.new_name);
    if (entry.st_dev != change.device || entry.st_ino != change.number) {
        throw Failure{change.new_name, ESTALE, "is not the same entry any more"};
    }
    switch (change.kind) {
        case Change::Kind::moved:
        case Change::Kind::trashed: {
            files::Handle before;
            try {
                before = files::open_directory(os_, change.old_directory);
                files::require_entering(os_, before.get(), change.old_directory);
            } catch (const Failure& failure) {
                // In contrast to an entry that is gone, its place may come back, so this is another kind of failure.
                throw Failure{failure.entry, 0, failure.reason()};
            }
            if (change.old_directory == change.new_directory &&
                is_other_spelling(now.get(), change.new_name, entry, change.old_name)) {
                if (os_.rename_over(now.get(), change.new_name, now.get(), change.old_name) == 0) break;
                throw Failure{change.new_name, errno, {}};
            }
            files::Transfer work(os_, progress_);
            work.move(now.get(), change.new_name, before.get(), change.old_name);
            copied.insert(copied.end(), work.copied().begin(), work.copied().end());
            if (change.kind == Change::Kind::trashed) trash_.forget({change.new_directory, change.new_name, change.trash_note});
            break;
        }
        case Change::Kind::created:
            // Something may have been written into it since then, so it is not removed for good.
            trash_.put(now.get(), change.new_directory, change.new_name);
            break;
        case Change::Kind::permissions:
            if (os_.set_mode_at(now.get(), change.new_name, change.old_mode) != 0) throw Failure{change.new_name, errno, {}};
            break;
    }
}

TakenBack Operations::take_back(const std::vector<Change>& changes) {
    TakenBack result;
    for (auto change = changes.rbegin(); change != changes.rend(); ++change) {
        try {
            if (progress_.cancelled) throw files::Cancelled{};
            take_back(*change, result.copied);
            ++result.done;
            if (change->kind != Change::Kind::created) {
                const bool moved = change->kind != Change::Kind::permissions;
                result.directory = moved ? change->old_directory : change->new_directory;
                result.name = moved ? change->old_name : change->new_name;
            }
        } catch (const files::Cancelled&) {
            result.remaining.push_back(*change);
        } catch (const Failure& failure) {
            result.failures.push_back(failure);
            if (failure.error == EEXIST) result.failures.back().entry = change->old_name;
            // An entry that is gone or was replaced will not come back; everything else can be tried again.
            if (failure.error != ENOENT && failure.error != ESTALE) result.remaining.push_back(*change);
        } catch (const std::exception& error) {
            result.failures.push_back({change->new_name, 0, error.what()});
            result.remaining.push_back(*change);
        }
    }
    std::reverse(result.remaining.begin(), result.remaining.end());
    return result;
}

void follow(const std::vector<Change*>& changes, const std::vector<files::Copied>& copied) {
    if (changes.empty()) return;
    // Sorted by the changes, because a large tree has many more entries.
    std::multimap<std::pair<dev_t, ino_t>, Change*> wanted;
    for (Change* change : changes) wanted.insert({{change->device, change->number}, change});
    for (const files::Copied& entry : copied) {
        const auto [first, last] = wanted.equal_range({entry.original.device, entry.original.number});
        for (auto found = first; found != last; ++found) {
            found->second->device = entry.made.device;
            found->second->number = entry.made.number;
        }
    }
}

}  // namespace model
