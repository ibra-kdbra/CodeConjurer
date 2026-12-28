#include "model/browser.hpp"

#include <algorithm>
#include <cerrno>
#include <unordered_map>

#include "term/text.hpp"

namespace model {

using files::Failure;

Browser::Browser(files::Os& os, files::Order order, bool show_hidden)
    : os_(os), order_(order), show_hidden_(show_hidden) {}

void Browser::arrive(files::Place place, const std::string& select) {
    here_ = std::move(place);
    filter_.clear();
    marks_.clear();
    listing_.read(os_, here_, order_);
    position_ = 0;
    top_ = 0;
    rebuild({}, 0);
    const auto remembered = remembered_.find(here_.path);
    if (remembered != remembered_.end()) {
        top_ = remembered->second.top;
        this->select(remembered->second.name);
    }
    if (!select.empty()) this->select(select);
    read_parent();
}

void Browser::go(files::Place place, const std::string& select) {
    files::require_entering(os_, place.handle->get(), place.path);
    if (here_.handle) {
        const files::Entry* entry = selected();
        remembered_[here_.path] = {entry ? entry->name : std::string(), top_};
        if (here_.path != place.path) previous_ = here_.path;
    }
    arrive(std::move(place), select);
}

void Browser::go(const std::string& path, const std::string& select) {
    go({path, std::make_shared<files::Handle>(files::open_directory(os_, path))}, select);
}

void Browser::enter_selected() {
    const files::Entry* entry = selected();
    if (!entry) return;
    const std::string name = entry->name;
    // Opened from here and not by its path, so that it works at any depth.
    go({files::join(here_.path, name),
        std::make_shared<files::Handle>(files::open_below(os_, here_.handle->get(), name))});
}

void Browser::leave() {
    if (here_.path == "/") return;
    go(files::parent_of(here_.path), files::name_of(here_.path));
}

void Browser::go_back() {
    if (!previous_.empty()) go(std::string(previous_));
}

void Browser::read_parent() {
    parent_ = {};
    parent_error_ = 0;
    above_ = {};
    if (here_.path == "/") return;
    const std::string path = files::parent_of(here_.path);
    try {
        above_ = {path, std::make_shared<files::Handle>(files::open_directory(os_, path))};
        parent_.read(os_, above_, order_);
        parent_error_ = parent_.error();
    } catch (const Failure& failure) {
        parent_error_ = failure.error;
    }
}

bool Browser::is_visible(const files::Entry& entry) const {
    if (!show_hidden_ && entry.is_hidden()) return false;
    return filter_.empty() || term::contains_ignoring_case(entry.name, filter_);
}

std::vector<std::string> Browser::visible_names() const {
    std::vector<std::string> names;
    names.reserve(count());
    for (std::size_t index = 0; index < count(); ++index) names.push_back(entry(index).name);
    return names;
}

void Browser::rebuild(const std::vector<std::string>& before, std::size_t position) {
    visible_.clear();
    for (std::size_t index = 0; index < listing_.entries().size(); ++index) {
        if (is_visible(listing_.entries()[index])) visible_.push_back(index);
    }
    position_ = 0;
    // Commands work on what is marked, so something invisible must not stay marked. If the list cannot be read, nothing can
    // be said about its entries.
    if (!marks_.empty() && listing_.error() == 0) {
        std::set<std::string> kept;
        for (std::size_t index = 0; index < count(); ++index) {
            if (is_marked(entry(index).name)) kept.insert(entry(index).name);
        }
        marks_ = std::move(kept);
    }
    if (before.empty() || count() == 0) return;
    if (select(before[position])) return;
    std::unordered_map<std::string_view, std::size_t> places;
    for (std::size_t index = 0; index < count(); ++index) places[entry(index).name] = index;
    for (std::size_t index = position + 1; index < before.size(); ++index) {
        if (const auto found = places.find(before[index]); found != places.end()) return move_to(found->second);
    }
    for (std::size_t index = position; index-- > 0;) {
        if (const auto found = places.find(before[index]); found != places.end()) return move_to(found->second);
    }
    move_to(position);  // nothing is as it was
}

void Browser::move(long long steps) {
    if (count() == 0) return;
    const long long target = static_cast<long long>(position_) + steps;
    position_ = static_cast<std::size_t>(std::clamp<long long>(target, 0, static_cast<long long>(count()) - 1));
}

void Browser::move_to(std::size_t index) { position_ = count() == 0 ? 0 : std::min(index, count() - 1); }

bool Browser::select(const std::string& name) {
    for (std::size_t index = 0; index < count(); ++index) {
        if (entry(index).name == name) {
            position_ = index;
            return true;
        }
    }
    return false;
}

void Browser::fit(std::size_t height) {
    height_ = std::max<std::size_t>(height, 1);
    const std::size_t margin = height_ >= 3 ? 1 : 0;
    const std::size_t first = position_ >= margin ? position_ - margin : 0;
    const std::size_t last = std::min(position_ + margin, count() == 0 ? 0 : count() - 1);
    if (top_ > first) top_ = first;
    if (last >= top_ + height_) top_ = last + 1 - height_;
    // No empty lines at the end as long as there are entries above.
    if (top_ + height_ > count()) top_ = count() > height_ ? count() - height_ : 0;
}

void Browser::toggle_mark() {
    const files::Entry* entry = selected();
    if (!entry) return;
    if (marks_.erase(entry->name) == 0) marks_.insert(entry->name);
}

std::vector<const files::Entry*> Browser::target_entries() const {
    std::vector<const files::Entry*> entries;
    if (marks_.empty()) {
        if (selected()) entries.push_back(selected());
        return entries;
    }
    for (std::size_t index = 0; index < count(); ++index) {
        if (is_marked(entry(index).name)) entries.push_back(&entry(index));
    }
    return entries;
}

std::vector<std::string> Browser::targets() const {
    std::vector<std::string> names;
    for (const files::Entry* entry : target_entries()) names.push_back(entry->name);
    return names;
}

void Browser::set_order(const files::Order& order) {
    order_ = order;
    const auto before = visible_names();
    const std::size_t position = position_;
    listing_.sort(order_);
    parent_.sort(order_);
    rebuild(before, position);
}

void Browser::show_hidden(bool show) {
    const auto before = visible_names();
    const std::size_t position = position_;
    show_hidden_ = show;
    rebuild(before, position);
}

void Browser::set_filter(const std::string& text) {
    const auto before = visible_names();
    const std::size_t position = position_;
    filter_ = text;
    rebuild(before, position);
}

// True if the path still leads to the directory that is open.
bool Browser::still_there() const {
    struct stat open {};
    if (os_.stat_file(here_.handle->get(), open) != 0) return false;
    struct stat now {};
    if (os_.stat_at(AT_FDCWD, here_.path, now, true) != 0) {
        if (errno == ENAMETOOLONG) return open.st_nlink > 0;
        // Something on the way has disappeared. Every other reason, such as a missing permission, is none to leave.
        return errno != ENOENT && errno != ENOTDIR;
    }
    return now.st_dev == open.st_dev && now.st_ino == open.st_ino;
}

bool Browser::refresh(std::string& notice, bool everything) {
    if (!still_there()) {
        const std::string lost = here_.path;
        std::string reason = "does not exist any more";
        for (std::string path = lost;; path = files::parent_of(path)) {
            try {
                files::Place place{path, std::make_shared<files::Handle>(files::open_directory(os_, path))};
                files::require_entering(os_, place.handle->get(), path);
                if (path == lost) {
                    // Replaced by another directory with the same name.
                    const files::Entry* entry = selected();
                    const std::string name = entry ? entry->name : std::string();
                    arrive(std::move(place), name);
                } else {
                    arrive(std::move(place), {});
                    notice = "\"" + lost + "\" " + reason;
                }
                return true;
            } catch (const Failure& failure) {
                if (path == "/") throw;
                if (path == lost && failure.error != ENOENT && failure.error != ENOTDIR) {
                    reason = "was replaced: " + failure.reason();
                }
            }
        }
    }

    std::vector<std::string> before = visible_names();
    const std::size_t position = position_;
    std::size_t first = 0;
    std::size_t last = 0;
    if (count() > 0) {
        // Without a filter the visible lines are neighbours in the listing; with one this is a little more than needed.
        first = visible_[std::min(top_, count() - 1)];
        last = visible_[std::min(top_ + height_, count()) - 1] + 1;
        last = std::min(last, first + 1000);
    }
    const int error_before = listing_.error();
    const bool changed = listing_.refresh(os_, here_, order_, first, last, everything);
    if (listing_.error() != 0 && error_before == 0 && !before.empty()) remembered_[here_.path] = {before[position], top_};
    if (changed) rebuild(before, position);
    if (listing_.error() == 0 && error_before != 0) {
        // The reason may have been one of a moment. The same entry has to be selected as before.
        if (const auto found = remembered_.find(here_.path); found != remembered_.end()) {
            top_ = found->second.top;
            select(found->second.name);
        }
    }
    bool parent_changed = false;
    if (above_.handle) {
        parent_changed = parent_.refresh(os_, above_, order_, 0, 0);
        parent_error_ = parent_.error();
    } else if (parent_error_ != 0) {
        const int error = parent_error_;
        read_parent();
        parent_changed = parent_error_ != error;
    }
    return changed || parent_changed;
}

}  // namespace model
