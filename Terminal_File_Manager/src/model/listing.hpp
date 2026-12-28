// The entries of one directory, kept up to date.
#pragma once

#include <string>
#include <vector>

#include "files/entry.hpp"
#include "files/order.hpp"
#include "files/paths.hpp"

namespace model {

class Listing {
public:
    // Reads everything.
    void read(files::Os& os, const files::Place& place, const files::Order& order);

    // Finds out whether something has changed and reads what is necessary for that: small directories completely, large
    // ones only if the directory itself says so or if `everything` is wanted, and in any case the entries [first, last),
    // which are visible. Returns true if anything is different now.
    bool refresh(files::Os& os, const files::Place& place, const files::Order& order, std::size_t first,
                 std::size_t last, bool everything = false);

    void sort(const files::Order& order) { files::arrange(entries_, order); }

    const std::vector<files::Entry>& entries() const { return entries_; }
    int error() const { return error_; }  // why the directory cannot be read, or 0

private:
    struct Stamp {
        timespec changed{};
        timespec status_changed{};
        bool settled = false;  // false: so new that a change in the same tick of the clock would go unnoticed
    };
    Stamp stamp_of(files::Os& os, const files::Place& place) const;

    std::vector<files::Entry> entries_;
    int error_ = 0;
    Stamp stamp_;
};

}  // namespace model
