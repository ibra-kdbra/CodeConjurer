#include "name_index.hpp"

#include <algorithm>

namespace jsonconverter::detail {

// The bytes of a name as symbols of nine bits. The ninth bit says "the name goes on", which keeps
// "ab" apart from "ab\0" and gives every name an end that no other name has at that place.
unsigned NameIndex::symbol_at(std::string_view name, std::size_t place) noexcept {
    return place < name.size() ? 0x100U | static_cast<unsigned char>(name[place]) : 0U;
}

std::size_t NameIndex::side_of(const Branch& branch, std::string_view name) noexcept {
    return (symbol_at(name, branch.place) & branch.bit) != 0 ? 1 : 0;
}

void NameIndex::reserve(std::size_t members) {
    // n members need n-1 branches.
    if (members > branches_.capacity() + unused_count_) {
        branches_.reserve(std::max(members, 2 * branches_.capacity()));
    }
}

Member* NameIndex::nearest(std::string_view name) const noexcept {
    Link link = root_;
    while (!link.ends()) {
        if (link.branch == none) {
            return nullptr;
        }
        const Branch& branch = branches_[link.branch];
        link = branch.sides[side_of(branch, name)];
    }
    return link.member;
}

Member* NameIndex::find(std::string_view name) const noexcept {
    Link link = root_;
    while (!link.ends()) {
        if (link.branch == none) {
            return nullptr;
        }
        const Branch& branch = branches_[link.branch];
        if (branch.place > name.size()) {
            // The names below differ only behind the end of `name`, so all of them are longer.
            // Without this, a short name could lead through as many branches as the longest has.
            return nullptr;
        }
        link = branch.sides[side_of(branch, name)];
    }
    // The tree has only looked at some bits; the comparison decides.
    return link.member->name() == name ? link.member : nullptr;
}

void NameIndex::add(Member& member) noexcept {
    const std::string_view name = member.name();
    const Member* const neighbour = nearest(name);
    if (neighbour == nullptr) {
        root_ = Link{&member, none};
        return;
    }

    // The highest bit of the first symbol that differs.
    const std::string_view other = neighbour->name();
    std::size_t place = 0;
    while (symbol_at(name, place) == symbol_at(other, place)) {
        ++place;
    }
    const unsigned difference = symbol_at(name, place) ^ symbol_at(other, place);
    unsigned bit = 0x100;
    while ((difference & bit) == 0) {
        bit >>= 1U;
    }

    // From the root on, the branches are ordered by the place in the name and then by the bit.
    Link* link = &root_;
    while (!link->ends()) {
        Branch& branch = branches_[link->branch];
        if (branch.place > place || (branch.place == place && branch.bit < bit)) {
            break;
        }
        link = &branch.sides[side_of(branch, name)];
    }

    Branch added{place, bit, {*link, *link}};
    added.sides[side_of(added, name)] = Link{&member, none};
    std::size_t slot = unused_;
    if (slot != none) {
        unused_ = branches_[slot].sides[0].branch;
        --unused_count_;
        *link = Link{nullptr, slot};
        branches_[slot] = added;
    } else {
        slot = branches_.size();
        *link = Link{nullptr, slot};  // before push_back, which has room and moves nothing
        branches_.push_back(added);
    }
}

void NameIndex::remove(std::string_view name) noexcept {
    Link* above = nullptr;  // the link to the branch from which `link` starts
    Link* link = &root_;
    while (!link->ends()) {
        if (link->branch == none) {
            return;
        }
        above = link;
        Branch& branch = branches_[link->branch];
        link = &branch.sides[side_of(branch, name)];
    }
    if (link->member->name() != name) {
        return;
    }
    if (above == nullptr) {
        root_ = Link{};
        return;
    }
    // The other side of the branch takes its place.
    const std::size_t slot = above->branch;
    Branch& branch = branches_[slot];
    *above = branch.sides[link == &branch.sides[0] ? 1 : 0];
    branch.sides[0] = Link{nullptr, unused_};
    unused_ = slot;
    ++unused_count_;
}

void NameIndex::clear() noexcept {
    branches_.clear();
    unused_ = none;
    unused_count_ = 0;
    root_ = Link{};
}

}  // namespace jsonconverter::detail
