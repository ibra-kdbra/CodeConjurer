#include "model/listing.hpp"

#include <time.h>

#include <algorithm>
#include <cerrno>
#include <cmath>

namespace model {
namespace {

constexpr std::size_t small_directory = 1000;

bool same_time(const timespec& a, const timespec& b) { return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec; }

bool same(const files::Entry& a, const files::Entry& b) {
    return a.name == b.name && a.number == b.number && a.device == b.device && a.size == b.size && a.mode == b.mode &&
           same_time(a.changed, b.changed) && a.user == b.user && a.group == b.group && a.error == b.error &&
           a.target == b.target && a.target_kind == b.target_kind && a.target_error == b.target_error &&
           a.target_executable == b.target_executable;
}

}  // namespace

Listing::Stamp Listing::stamp_of(files::Os& os, const files::Place& place) const {
    Stamp stamp;
    struct stat info {};
    if (os.stat_file(place.handle->get(), info) != 0) return stamp;
    stamp.changed = info.st_mtim;
    stamp.status_changed = info.st_ctim;
    // Some file systems count in steps of two seconds.
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    stamp.settled = std::llabs(static_cast<long long>(now.tv_sec) - info.st_mtim.tv_sec) > 2;
    return stamp;
}

void Listing::read(files::Os& os, const files::Place& place, const files::Order& order) {
    // Taken before the reading: what changes in the meantime is read again next time.
    stamp_ = stamp_of(os, place);
    std::vector<std::string> names;
    error_ = os.list(place.handle->get(), names) == 0 ? 0 : errno;
    entries_.clear();
    entries_.reserve(names.size());
    for (const std::string& name : names) {
        files::Entry entry = files::examine(os, place.handle->get(), name);
        if (entry.error != ENOENT) entries_.push_back(std::move(entry));  // otherwise deleted since then
    }
    sort(order);
}

bool Listing::refresh(files::Os& os, const files::Place& place, const files::Order& order, std::size_t first,
                      std::size_t last, bool everything) {
    const Stamp now = stamp_of(os, place);
    const bool directory_changed = !stamp_.settled || !same_time(now.changed, stamp_.changed) ||
                                   !same_time(now.status_changed, stamp_.status_changed);
    if (everything || directory_changed || entries_.size() <= small_directory) {
        const std::vector<files::Entry> before = std::move(entries_);
        const int error_before = error_;
        read(os, place, order);
        return error_ != error_before || before.size() != entries_.size() ||
               !std::equal(before.begin(), before.end(), entries_.begin(), same);
    }
    bool changed = false;
    for (std::size_t index = first; index < std::min(last, entries_.size()); ++index) {
        files::Entry entry = files::examine(os, place.handle->get(), entries_[index].name);
        if (same(entry, entries_[index])) continue;
        entries_[index] = std::move(entry);
        changed = true;
    }
    if (changed) sort(order);
    return changed;
}

}  // namespace model
