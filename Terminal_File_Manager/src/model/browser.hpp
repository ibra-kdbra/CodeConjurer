// Where the user is: the current directory with its selected and marked entries, and the directory above it. The
// selection belongs to an entry and not to a line.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "files/order.hpp"
#include "files/paths.hpp"
#include "model/listing.hpp"

namespace model {

class Browser {
public:
    Browser(files::Os& os, files::Order order, bool show_hidden);

    // Goes to another directory and selects this entry there, or the one that was selected the last time. This and every
    // other way to a directory throws files::Failure and stays where it is if the directory may not be entered.
    void go(files::Place place, const std::string& select = {});
    void go(const std::string& path, const std::string& select = {});
    void enter_selected();  // a directory or a link to one
    void leave();           // to the parent directory, where the one from which we come is selected
    void go_back();         // to the directory before
    bool can_go_back() const { return !previous_.empty(); }

    const files::Place& here() const { return here_; }

    // The visible entries in their order.
    std::size_t count() const { return visible_.size(); }
    const files::Entry& entry(std::size_t index) const { return listing_.entries()[visible_[index]]; }
    int error() const { return listing_.error(); }
    std::size_t total_count() const { return listing_.entries().size(); }  // with those that are hidden or filtered

    std::size_t position() const { return position_; }              // 0 if there is nothing
    const files::Entry* selected() const { return count() == 0 ? nullptr : &entry(position_); }
    void move(long long steps);       // stops at the ends
    void move_to(std::size_t index);
    bool select(const std::string& name);

    // Makes sure that the selected entry and one next to it on each side are among the `height` lines that are shown.
    void fit(std::size_t height);
    std::size_t top() const { return top_; }

    void toggle_mark();
    void clear_marks() { marks_.clear(); }
    void unmark(const std::string& name) { marks_.erase(name); }
    bool is_marked(const std::string& name) const { return marks_.count(name) != 0; }
    std::size_t mark_count() const { return marks_.size(); }
    // The names that a command works on: the marked ones, otherwise the selected one.
    std::vector<std::string> targets() const;
    std::vector<const files::Entry*> target_entries() const;

    void set_order(const files::Order& order);
    const files::Order& order() const { return order_; }
    void show_hidden(bool show);
    bool shows_hidden() const { return show_hidden_; }
    void set_filter(const std::string& text);
    const std::string& filter() const { return filter_; }
    bool is_visible(const files::Entry& entry) const;

    // Takes over what other programs have changed. Returns true if the picture is different now. If the directory has
    // disappeared, the next one above it that can be entered is the current one, and `notice` says so. In a large
    // directory only what is visible is examined, as long as nothing was added or removed, unless `everything` is wanted.
    bool refresh(std::string& notice, bool everything = false);

    // The directory above; empty in "/".
    const std::vector<files::Entry>& parent_entries() const { return parent_.entries(); }
    int parent_error() const { return parent_error_; }

private:
    struct Remembered {
        std::string name;
        std::size_t top = 0;
    };
    void arrive(files::Place place, const std::string& select);
    void read_parent();
    // Finds out what is visible now and keeps the selection on its entry, or else on the nearest one after it.
    void rebuild(const std::vector<std::string>& before, std::size_t position);
    std::vector<std::string> visible_names() const;
    bool still_there() const;

    files::Os& os_;
    files::Order order_;
    bool show_hidden_;
    std::string filter_;
    files::Place here_;
    Listing listing_;
    std::vector<std::size_t> visible_;
    std::size_t position_ = 0;
    std::size_t top_ = 0;
    std::size_t height_ = 1;
    std::set<std::string> marks_;
    std::map<std::string, Remembered> remembered_;
    std::string previous_;

    files::Place above_;
    Listing parent_;
    int parent_error_ = 0;
};

}  // namespace model
